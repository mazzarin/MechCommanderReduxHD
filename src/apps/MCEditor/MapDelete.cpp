#include "stdafx.h"
#include "MapDelete.h"
#include "DaoDatabase.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "MapPack.h"
#include "MissionForce.h"
#include "MissionKind.h"
#include "MissionRecordSet.h"
#include "MissionTextFile.h"
#include "OwnScript.h"
#include "UnitRecord.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <vector>

void deleteMap(DaoDatabase& database, const CString& name)
{
    const CString data = EditorDataPath() + "\\Data\\";
    const CString missions = data + "Missions\\";
    // Asked while its text and row are there to say.
    const std::optional<bool> kind = isMatchMission(database, name);
    std::vector<CString> ownBriefings;

    for (const bool isMatch : {true, false})
    {
        if (kind.value_or(isMatch) == isMatch)
        {
            std::ranges::move(ownBriefingsOf(database, name, isMatch), std::back_inserter(ownBriefings));
        }
    }

    for (const char* extension : EDITOR_MAP_FILE_EXTENSIONS)
    {
        DeleteFile(data + "Terrain\\" + name + extension);
    }

    for (const char* suffix : EDITOR_MISSION_FILE_SUFFIXES)
    {
        DeleteFile(missions + name + suffix);
    }

    // The original deletes NAME.txt, isNAME.txt and cNAME.txt whichever kind it is: cross.txt with the mission ross.
    for (const CString& briefing : ownBriefings)
    {
        DeleteFile(briefing);
    }

    for (const bool isMatch : {true, false})
    {
        for (const CString& file : launchFilesOf(name, isMatch))
        {
            DeleteFile(file);
        }
    }

    DeleteFile(missionTextPath(name));
    DeleteFile(ownScriptPath(name));
    deleteOwnFiles(name, {});

    // A campaign called the same keeps what its packages are known by.
    if (!keptExpansion(name).has_value())
    {
        DeleteFile(mapPackPath(name));
    }

    MissionRecordSet rows(&database);
    rows.Open(dbOpenDynaset, nullptr, 0);
    CString ofMission;
    ofMission.Format("[MissionName] = '%s'", static_cast<LPCTSTR>(name));
    UnitRecord units(&database);
    units.Open(dbOpenDynaset, nullptr, 0);
    const CString scripts = missions + "Warriors\\";

    for (BOOL found = rows.FindFirst(ofMission); found; found = rows.FindNext(ofMission))
    {
        DeleteFile(scripts + rows.m_ScriptFileName + ".fit");
        DeleteFile(QuickOrdersPath(rows.m_ScriptFileName));
        // The original looks the units up by the first mission's id for every mission of the name.
        CString ofUnits;
        ofUnits.Format("[MissionID] = %ld", rows.m_MissionID);

        for (BOOL unit = units.FindFirst(ofUnits); unit; unit = units.FindNext(ofUnits))
        {
            // Port-only (Redux HD): not a script the map maker wrote, whatever its name: another map's units may run it too.
            if (units.m_BrainFile.CompareNoCase(ordersScriptOf(name)) == 0)
            {
                DeleteFile(scripts + units.m_BrainFile + ".abl");
            }
        }

        // (The schema ties the mission's other rows to its own.)
        EditorMap::deleteSalvage(database, rows.m_MissionID);
        rows.Delete();
    }
}
