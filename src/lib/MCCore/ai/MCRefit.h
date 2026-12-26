#pragma once

#include "lib/MCOptionalRef.h"

class MCMover;

/// <summary>
/// Port-only: PREFS "RepairWalkOut" (gameplay): 1 has a mech repaired at a repair bay walk out of it by itself, as the
/// original's repair order means it to (OB-197: the original's power-up dropped the walk, so the mech stayed in the bay
/// until ordered out); 0 as the original. Off by default. In every kind of game, with no match rule: the host's game,
/// which runs every unit's orders in a match as in co-op (MCMechWarrior::MainDecisionTree), decides for them all, and a
/// host without it keeps the original's (<see cref="MCRepairWalkOutInForce"/>). The walk is the unit's moves, which the
/// other games are sent as any others.
/// </summary>
extern int GRepairWalkOut;

/// <summary>Whether a repaired mech walks out of its bay by itself: RepairWalkOut, in every kind of game.</summary>
[[nodiscard]] bool MCRepairWalkOutInForce();

/// <summary>What a round of repairs a match's server sends says it is (MCWeaponHitChunk::Cause).</summary>
constexpr int32_t RefitCause = -5;
/// <summary>An ammo truck's round, of ammunition alone (<see cref="RefitCause"/>).</summary>
constexpr int32_t AmmoRefitCause = -6;
/// <summary>The step refit points are spent and told in.</summary>
constexpr float RefitPointStep = 0.25f;

/// <summary>
/// Whether <paramref name="mover"/>, a 'Mech or a vehicle, has anything a round of repairs would mend: armor or internal
/// structure below its maximum (not a destroyed arm's or turret's), or ammunition; only the ammunition with
/// <paramref name="ammoOnly"/>.
/// </summary>
bool MCNeedsRefit(MCMover& mover, bool ammoOnly);

/// <summary>
/// One round of repairs on <paramref name="mover"/> from <paramref name="refitPoints"/>: a share of RefitAmount
/// spread over the armor and internal structure that need it (not destroyed arms), then the ammunition (only the
/// ammunition with <paramref name="ammoOnly"/>). <paramref name="pointsUsed"/> gets the points spent, rounded to
/// quarters; <paramref name="pointsToTell"/> (port-only), what a match's server tells the other games to make the same
/// round with: quarters as its message has them, never fewer than were really spent (the round itself spends no more
/// than it needs), nor more than there were.
/// </summary>
/// <returns>1 when the mover needs nothing more (or there were no points), else 0.</returns>
int32_t DoRefit(MCMover& mover, float refitPoints, float& pointsUsed, int ammoOnly,
                MCOptionalRef<float> pointsToTell = std::nullopt);
