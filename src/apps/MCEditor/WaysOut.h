#pragma once

#include "mission/MCScriptPlace.h"

#include <vector>

class EditorMap;
class MoverObject;
class ScenarioMap;

/// <summary>
/// Port-only (Redux HD): whether cell (<paramref name="col"/>, <paramref name="row"/>) of <paramref name="map"/> is past
/// its edge, which cuts its corners off: no player's unit gets there (MCMover::SetPosition).
/// </summary>
bool isPastEdge(const EditorMap& map, int32_t col, int32_t row);

/// <summary>
/// Port-only (Redux HD): whether <paramref name="unit"/> withdraws, by its own orders or those an event of
/// <paramref name="map"/> gives it.
/// </summary>
bool withdraws(const EditorMap& map, const MoverObject& unit);

/// <summary>
/// Port-only (Redux HD): the places past the edge of <paramref name="map"/> that its units which withdraw run to
/// (mission/MCOrdersScript.h): cells all round it, far enough apart, that <paramref name="movement"/> lets them walk to.
/// Empty where no unit withdraws, by its own orders or an event's.
/// </summary>
std::vector<MCScriptPlace> waysOutOf(const EditorMap& map, const ScenarioMap& movement);
