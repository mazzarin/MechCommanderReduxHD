#pragma once

#include "mission/MCMissionForce.h"

/// <summary>The most mechs and vehicles the player may own (inventory and force; a game rule).</summary>
inline constexpr int32_t OriginalMaxUnits = MCForceLimit::Owned;

/// <summary>From this many units on, a purchase warns that the limit is near.</summary>
inline constexpr int32_t OriginalUnitWarning = 40;

/// <summary>Port-only (MoreUnits): the most mechs and vehicles a player may own.</summary>
inline constexpr int32_t RaisedMaxUnits = 200;

/// <summary>Port-only (MoreUnits): from this many units on, a purchase warns that the limit is near.</summary>
inline constexpr int32_t RaisedUnitWarning = 160;

/// <summary>
/// Port-only: PREFS "MoreUnits" (gameplay): 1 lets the player own <see cref="RaisedMaxUnits"/> mechs and vehicles,
/// warned from <see cref="RaisedUnitWarning"/>; 0 as the original, 50 warned from 40. Off by default. One limit in every
/// kind of game: a match's and co-op's purchases too (<see cref="MaxUnits"/>).
/// </summary>
extern int GMoreUnits;

/// <summary>The player's resource points.</summary>
extern int32_t ResourcePoints;

/// <summary>
/// The most mechs and vehicles the player may own: the original's 50, or <see cref="RaisedMaxUnits"/> with MoreUnits, in
/// every kind of game (a match's drop is held by its slots, not this). Every count against the limit asks it.
/// </summary>
int32_t MaxUnits();

/// <summary>
/// From how many units on a purchase warns that the limit is near: the original's 40, or
/// <see cref="RaisedUnitWarning"/> with MoreUnits outside a match.
/// </summary>
int32_t UnitWarning();

/// <summary>How many mechs and vehicles the player owns (inventory and force).</summary>
int32_t NumUnits();

/// <summary>How many units a purchase may buy: the room left under <see cref="MaxUnits"/>, or the stock when that is less.</summary>
int32_t MaxPurchase(int32_t available);

/// <summary>1998's message as the player owns as many units as allowed (<see cref="MaxUnits"/>).</summary>
std::string UnitLimitText();

/// <summary>
/// What a purchase of units says once done, in both menu styles: that the limit is near (<see cref="UnitWarning"/>) or
/// reached; empty with neither.
/// </summary>
std::string UnitWarningText();
