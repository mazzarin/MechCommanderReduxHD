#pragma once

class DreditorDoc;

/// <summary>
/// File > Write Distribution File of <paramref name="document"/>'s map, open in <paramref name="parent"/>: saves the map in
/// full, asks where the file goes, and writes it: Redux HD's own (.mcgmap, MapPack.h), with who made the map and the version,
/// which the box has too, or a .dpk for the original game's players (DistributionWrite.h). It's asked again until a file is
/// written there, or for a .dpk can be.
/// </summary>
void writeDistributionFile(CWnd& parent, DreditorDoc& document);
