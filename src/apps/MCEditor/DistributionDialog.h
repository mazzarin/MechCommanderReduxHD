#pragma once

#include <expected>
#include <functional>
#include <optional>

#include "MapPack.h"

class DreditorDoc;

/// <summary>
/// File > Write Distribution File of <paramref name="document"/>'s map, open in <paramref name="parent"/>: saves the map in
/// full, asks where the file goes, and writes it: Redux HD's own (.mcgmap, MapPack.h), with who made the map and the version,
/// which the box has too, or a .dpk for the original game's players (DistributionWrite.h). It's asked again until a file is
/// written there.
/// </summary>
void writeDistributionFile(CWnd& parent, DreditorDoc& document);

/// <summary>Writes a distribution file, or gives why it couldn't be: empty when the map maker gave it up.</summary>
using WriteDistribution = std::function<std::expected<void, CString>(const CString& path, const MapPackAsked& asked)>;

/// <summary>
/// Asks in <paramref name="parent"/> where the distribution file of the map or campaign with the files' name
/// <paramref name="name"/> goes and what it says, and again until <paramref name="write"/> has written it. Only a map
/// <paramref name="canBeDpk"/>.
/// </summary>
/// <returns>Its path; none when the box was cancelled.</returns>
std::optional<CString> askDistributionFile(CWnd& parent, const CString& name, bool canBeDpk,
                                           const WriteDistribution& write);
