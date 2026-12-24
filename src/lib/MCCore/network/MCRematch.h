#pragma once

// Port-only (Redux HD; SPEC-rematch.md): REMATCH for every player. Each player of a match chooses REMATCH or DONE on
// their own results, and REMATCH goes straight to the room with the players who chose it (network/MCRoomEnd.h hosts and
// follows the room's next session under the results). Each game keeps the match's players by name with their choices:
// its own as it's made, the others' as they say them (MCMPMessageType::RematchChoice), every game telling its own again
// as it joins the next session, so a late arrival has them all. A player gone without REMATCH chose DONE. The results
// show the others' choices in a line under their title; the room shows who is still on their results.

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace MCRematch
{
    /// <summary>A player's choice on its results (MCMPMessageType::RematchChoice's value).</summary>
    enum class MCChoice : int32_t
    {
        /// <summary>Not chosen yet: still reading the results.</summary>
        None = 0,
        Rematch = 1,
        Done = 2,
    };

    /// <summary>One of the match's players and its choice.</summary>
    struct MCPlayer
    {
        std::string Name;
        MCChoice Choice = MCChoice::None;
        /// <summary>This game's own player.</summary>
        bool Me = false;
        /// <summary>Its colour class in the match (MCChatView::ColourOf its number).</summary>
        std::string Colour;
        /// <summary>Its build takes REMATCH for every player (MCMatchFeature::RematchAll): it chooses on its results.</summary>
        bool Chooses = false;
        /// <summary>
        /// The session's player it is (the battle's, from the match's start), then the one its choice was last heard from:
        /// while that player is still in the session, another of the same name (a newcomer taking the name) isn't heard
        /// for it. In the next session the first of its name to speak for it is.
        /// </summary>
        uint32_t HeardFrom = 0;
        /// <summary>The session's player it was at START, whatever its number since: its slot's in the match's picks.</summary>
        uint32_t AtStart = 0;
    };

    /// <summary>
    /// The match starts: its players (each by name, its colour, and whether it's this game's), none chosen, the last
    /// match's choices and its start forgotten.
    /// </summary>
    void MatchStarts(std::vector<MCPlayer> players);

    /// <summary>The match's player named <paramref name="name"/>, other than this game's (none for a name not in it).</summary>
    const MCPlayer* Other(std::string_view name);

    /// <summary>
    /// The match's player session player <paramref name="playerId"/> is, other than this game's: the one it was in the
    /// battle, else one of its name (two players of one name each their own), not one who is still here as another.
    /// </summary>
    const MCPlayer* OtherOf(uint32_t playerId);

    /// <summary>
    /// Port fix (Redux HD): the match's battle starts: a choice of the last match's, heard since START, is forgotten. One
    /// gone since stays done.
    /// </summary>
    void BattleStarts();

    /// <summary>
    /// The number session player <paramref name="playerId"/> had at START: its own, in the match's session; in the room's
    /// next, whose numbers are new, that of the match's player it is, which it then speaks for (two of one name each its
    /// own). None (0) for a player who wasn't in the match; its own with no match kept.
    /// </summary>
    uint32_t AtStart(uint32_t playerId);

    /// <summary>No match's choices kept: a room left, a match's way back to the games.</summary>
    void Forget();

    /// <summary>Whether a match's choices are kept (from its start until it's forgotten).</summary>
    bool Kept();

    /// <summary>This game's own choice, kept and told to everyone in its session.</summary>
    void Choose(MCChoice choice);

    /// <summary>This game's own choice.</summary>
    MCChoice Own();

    /// <summary>Player <paramref name="playerId"/>'s choice <paramref name="value"/> (its RematchChoice), by its name.</summary>
    void Heard(uint32_t playerId, int32_t value);

    /// <summary>
    /// Player <paramref name="playerId"/> leaves this game's session: one of the match's who hadn't chosen REMATCH chose
    /// DONE. One who had is following the host to the next session, unless the room is kept (MCRoomEnd::KeepsRoom): done
    /// then too. Asked before the session forgets the player.
    /// </summary>
    void PlayerLeft(uint32_t playerId);

    /// <summary>
    /// Player <paramref name="playerId"/> joins this game's session: one of the match's who had left it (DONE, or its game
    /// gone) comes back as any player joins, its room opening, so it chose REMATCH after all. (A game still on its results
    /// follows without having left: its choice stands, and with another of its name it can't be told from that one, it
    /// waits for its room's opening, <see cref="RoomOpenedBy"/>.) Asked again of everyone as a player leaves a kept room:
    /// one back before their old self had gone is that player from then on, and nobody else's choice changes.
    /// </summary>
    void JoinedAgain(uint32_t playerId);

    /// <summary>This game's own choice told again, to everyone in the session it has just joined (the room's next).</summary>
    void TellAgain();

    /// <summary>
    /// Player <paramref name="playerId"/>'s room has opened (its MCMPMessageType::SeatsInPlace): one of the match's that
    /// hadn't chosen, or had left, chose REMATCH, whether or not its word has come yet.
    /// </summary>
    void RoomOpenedBy(uint32_t playerId);

    /// <summary>The match's players and their choices, in the match's order.</summary>
    std::span<const MCPlayer> Players();

    /// <summary>The choice of the match's player <paramref name="name"/> (None for a name not in the match).</summary>
    MCChoice ChoiceOf(std::string_view name);

    /// <summary>Counts every change of a choice or the start, so a screen can tell when to show them again.</summary>
    uint32_t Changes();

    /// <summary>The rematch has started without this game (the host's START): its REMATCH goes.</summary>
    void Started();

    /// <summary>Whether the rematch has started without this game.</summary>
    bool HasStarted();

    /// <summary>The word the results say a choice in (*Rematch*, *Done*; nothing for none).</summary>
    std::string_view WordOf(MCChoice choice);
}
