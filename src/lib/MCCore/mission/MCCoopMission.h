#pragma once

// Port-only (Redux HD; the workspace's SPEC-coop.md, "In the mission" and "Pause, ending early and marks"): what a co-op
// mission's players do together beside their units. The host's pause stops the mission on every game, refused until
// every game has loaded it, and a guest's game shows a banner naming the host. The host ends the mission early for
// everyone, after a confirmation that names it: single player's loss (3). Any seated player marks a spot, shown on every
// minimap in their colour for a few seconds. A strike from the players' one pool is named in every game's chat with
// whoever called it. Their state is the battle model's (iface/MCBattleModel.h), shown by both styles.

#include "lib/MCVector3D.h"

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace MCCoopMission
{
    /// <summary>The result the host's early end gives every game: single player's 3, a loss with no points.</summary>
    inline constexpr uint32_t EarlyEndResult = 3;

    /// <summary>Whether this game plays a co-op mission with company, its battle running (its start sent to every game).</summary>
    bool InMission();

    /// <summary>
    /// Whether this game is a co-op mission's host and may pause it for everyone: every game has loaded the mission (the
    /// host sends its start only once every game has checked in) and its start-up is over.
    /// </summary>
    bool CanPause();

    /// <summary>
    /// The host's pause (<paramref name="paused"/>) or its end: this game's mission stopped or let go, and every guest's
    /// with it (MCMultiPlayer::SendCoopPause).
    /// </summary>
    void HostPause(bool paused);

    /// <summary>
    /// A guest takes its host's pause, or its end (MCMPMessageType::CoopPause): the mission stopped or let go, the battle
    /// model naming the host (<paramref name="hostId"/>, the session's id) for the banner while it is paused.
    /// </summary>
    void TakePause(uint32_t hostId, bool paused);

    /// <summary>Whether the mission is paused by its host here, a guest's game: its banner shows.</summary>
    bool PausedByHost();

    /// <summary>
    /// Whether a co-op mission is paused by its host here, on the host's game or a guest's: its clock and its script's
    /// timers stand still (MCScenario::Run, MCGuiTimerManager::RunTimers).
    /// </summary>
    bool Paused();

    /// <summary>
    /// The mission ends (its results come, or a map's preview ends): a co-op pause goes with it, the banner closed and
    /// every mark gone.
    /// </summary>
    void MissionEnding();

    /// <summary>
    /// Where the co-op campaign's mission stands, as its rows say it ("Operation 1, Mission 1"); "the mission" when this
    /// game has no co-op campaign or its data names none.
    /// </summary>
    std::string MissionName();

    /// <summary>The host's early end's question: "Abort Operation 1, Mission 1 for everyone?".</summary>
    std::string EndEarlyQuestion();

    /// <summary>
    /// The host ends the mission early for everyone: the pause let go, then every game's result
    /// <see cref="EarlyEndResult"/> (MCMultiPlayer::SendEndScenario). The host stays in the session, as each guest does:
    /// the results and the campaign's way on are co-op's.
    /// </summary>
    void EndEarly();

    /// <summary>Whether this game's player may mark a spot: a seated player in a co-op mission.</summary>
    bool CanMark();

    /// <summary>
    /// This game's player marks <paramref name="spot"/> on every minimap: their own at once, everyone's by a message
    /// (MCMultiPlayer::SendCoopMark). Nothing when they <see cref="CanMark"/> not.
    /// </summary>
    void Mark(const MCVector3D& spot);

    /// <summary>
    /// Player <paramref name="playerId"/>'s mark at <paramref name="spot"/> (on the map, checked by the message's handler)
    /// on this game's minimap, in their colour; whether they have a seat (one with none marks nothing).
    /// </summary>
    bool TakeMark(uint32_t playerId, const MCVector3D& spot);

    /// <summary>The minimap's colour (a palette index) of player <paramref name="playerNumber"/>'s marks: their chat colour's nearest.</summary>
    uint8_t MarkColor(int32_t playerNumber);

    /// <summary>
    /// What a mark looks like <paramref name="age"/> after it was made: its ring's radius in the minimap's pixels, closing
    /// in on the spot over its first moments, then held; none once it is gone.
    /// </summary>
    int32_t MarkRing(std::chrono::steady_clock::duration age);

    /// <summary>
    /// The chat's line for a strike of type <paramref name="strikeType"/> (CallArtillery's: small, large, sensor probe,
    /// camera drone; 4-7 a match's same) called by <paramref name="name"/> (in the chat's 1998 bytes): "Talon called a
    /// sensor probe."; empty for another type.
    /// </summary>
    std::string StrikeLine(std::string_view name, int32_t strikeType);

    /// <summary>
    /// A strike from the players' pool, of type <paramref name="strikeType"/>, called by commander
    /// <paramref name="commanderId"/>: its line in this game's chat naming the player (CallArtillery runs on every game).
    /// </summary>
    void SayStrike(int32_t commanderId, int32_t strikeType);
}
