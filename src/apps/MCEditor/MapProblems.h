#pragma once

#include "network/MCMapProblems.h"

class EditorMap;
class EditorObject;
class ScenarioMap;

// Port-only (Redux HD): what is wrong with the map in the editor (network/MCMapProblems.h), for the Problems pane and
// for the save, which refuses or asks by the same findings (EditorMap::checkProblems).

/// <summary>
/// What <paramref name="map"/>'s problems are worked out from: its counts, the orders whose targets are gone, the controls
/// with nothing linked and, by <paramref name="movement"/> (its movement map as it is now, or null), the pieces on
/// blocked cells.
/// </summary>
/// <remarks>
/// It reads each list once and, for a match map any game can play, the tiles; quick enough to run when the pointer is
/// idle after an edit (MainFrame).
/// </remarks>
MCMapFacts mapFactsOf(EditorMap& map, const ScenarioMap* movement);

/// <summary>Whether <paramref name="movement"/> lets nothing walk on cell (<paramref name="col"/>, <paramref name="row"/>).</summary>
bool isCellBlocked(const ScenarioMap& movement, int32_t col, int32_t row);

/// <summary>
/// The units of <paramref name="map"/> whose own script isn't there: the game stops as the mission loads.
/// </summary>
std::vector<MCUnscriptedUnit> unscriptedUnits(const EditorMap& map);

/// <summary>
/// The units that can't move from where they start (1998's own check, part of 0x0044b560): on a cell
/// <paramref name="movement"/> blocks, with none open beside it.
/// </summary>
std::vector<MCMapPiece> stuckUnits(const EditorMap& map, const ScenarioMap& movement);

/// <summary>Whether <paramref name="object"/> is what <paramref name="piece"/> names, on its cell.</summary>
bool isPiece(const EditorObject& object, const MCMapPiece& piece);

/// <summary>
/// The object, unit or drop zone <paramref name="piece"/> names, where it still stands on its cell; null otherwise (a
/// wall or bridge has none).
/// </summary>
EditorObject* pieceAt(EditorMap& map, const MCMapPiece& piece);
