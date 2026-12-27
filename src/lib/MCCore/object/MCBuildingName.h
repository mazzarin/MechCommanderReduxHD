#pragma once

#include "mission/MCBuildingLabels.h"

#include <string>
#include <vector>

class MCFitIniFile;
class MCGameObject;

/// <summary>Gives <paramref name="object"/> its name as 1998's setBuildingName does: a building or a turret; no other.</summary>
void MCNameBuilding(MCGameObject& object, const std::string& name);

/// <summary>
/// Port-only (Redux HD): the names a map maker gave buildings (mission/MCBuildingLabels.h) in <paramref name="mission"/>,
/// a mission's FIT file; the log says when they are damaged.
/// </summary>
std::vector<MCBuildingLabel> MCBuildingLabelsOf(MCFitIniFile& mission);

/// <summary>Gives the buildings of the map in play those names, a gate too.</summary>
void MCNameBuildings(const std::vector<MCBuildingLabel>& labels);
