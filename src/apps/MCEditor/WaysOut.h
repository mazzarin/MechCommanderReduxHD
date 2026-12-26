#pragma once

#include "mission/MCScriptPlace.h"

#include <vector>

class EditorMap;
struct ScenarioMap;

/// <summary>
/// Port-only (Redux HD): the places past the edge of <paramref name="map"/> that its units which withdraw run to
/// (mission/MCOrdersScript.h): cells all round it, far enough apart, that <paramref name="movement"/> lets them walk to.
/// Empty where no unit withdraws, by its own orders or an event's.
/// </summary>
std::vector<MCScriptPlace> waysOutOf(const EditorMap& map, const ScenarioMap& movement);
