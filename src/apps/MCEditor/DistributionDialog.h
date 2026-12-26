#pragma once

class DreditorDoc;

/// <summary>
/// Port-only (Redux HD): asks where map <paramref name="name"/>'s distribution file goes, and writes it when it's Redux
/// HD's own (.mcgmap, MapPack.h), with who made the map and the version, which the box has too. Asked again until a file
/// is written there, or for a .dpk can be. The map is to be saved.
/// </summary>
/// <returns>The path of the .dpk to write, for the original game's players; empty when there's none to.</returns>
CString askDistributionFile(CWnd& parent, DreditorDoc& document, const CString& name);

/// <summary>Plays the sound a distribution file is done with.</summary>
void playDistributionSound();

/// <summary>
/// Port-only (Redux HD): plays that sound for the distribution file <paramref name="path"/>, or says that it couldn't be
/// written when it isn't <paramref name="isWritten"/>. The original played it either way.
/// </summary>
void tellDistributionFile(const CString& path, bool isWritten);
