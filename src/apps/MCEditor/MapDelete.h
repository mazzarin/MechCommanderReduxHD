#pragma once

class DaoDatabase;

/// <summary>
/// Deletes the map <paramref name="name"/> and its mission: their files in Data\Terrain, Data\Missions and Data\SaveGame,
/// its units' scripts, and its rows in <paramref name="database"/> (the rest of the mission's go with them).
/// </summary>
/// <remarks>
/// 0x00427930, the Open box's. EB-112 fixed: the Save box's own (in 0x00425350's class) left the rows and the units'
/// scripts, so a map saved later under the name had the deleted one's mission to open with. Port-only (Redux HD): the
/// mission's text and what its last Quick Save kept go too, and a briefing that is another mission's stays (MissionKind.h).
/// </remarks>
/// <returns>
/// Port-only (Redux HD): whether it's gone. A file that can't be deleted is said, and the map stays: the original deleted
/// the others and the rows, and the game went on listing a mission the editor no longer had.
/// </returns>
bool deleteMap(DaoDatabase& database, const CString& name);
