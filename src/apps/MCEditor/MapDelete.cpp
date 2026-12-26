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

namespace
{
    /// <summary>Port-only (Redux HD): said of a file that keeps its map from being deleted.</summary>
    constexpr const char* NOT_DELETED = "Couldn't delete %s. The map is still in the list.";
}

bool deleteMap(DaoDatabase& database, const CString& name)
{
    const CString data = EditorDataPath() + "\\Data\\";
    const CString missions = data + "Missions\\";
    const CString scripts = missions + "Warriors\\";
    // Asked while its text and row are there to say.
    const std::optional<bool> kind = isMatchMission(database, name);
    std::vector<CString> files;

    for (const char* suffix : EDITOR_MISSION_FILE_SUFFIXES)
    {
        files.push_back(missions + name + suffix);
    }

    for (const bool isMatch : {true, false})
    {
        // The original deletes NAME.txt, isNAME.txt and cNAME.txt whichever kind it is: cross.txt with the mission ross.
        if (kind.value_or(isMatch) == isMatch)
        {
            std::ranges::move(ownBriefingsOf(database, name, isMatch), std::back_inserter(files));
        }

        std::ranges::move(launchFilesOf(name, isMatch), std::back_inserter(files));
    }

    files.push_back(missionTextPath(name));
    files.push_back(ownScriptPath(name));

    // A campaign called the same keeps what its packages are known by.
    if (!keptExpansion(name).has_value())
    {
        files.push_back(mapPackPath(name));
    }

    MissionRecordSet rows(&database);
    rows.Open(dbOpenDynaset, nullptr, 0);
    CString ofMission;
    ofMission.Format("[MissionName] = '%s'", static_cast<LPCTSTR>(name));
    UnitRecord units(&database);
    units.Open(dbOpenDynaset, nullptr, 0);

    for (BOOL found = rows.FindFirst(ofMission); found; found = rows.FindNext(ofMission))
    {
        files.push_back(scripts + rows.m_ScriptFileName + ".fit");
        files.push_back(QuickOrdersPath(rows.m_ScriptFileName));
        // The original looks the units up by the first mission's id for every mission of the name.
        CString ofUnits;
        ofUnits.Format("[MissionID] = %ld", rows.m_MissionID);

        for (BOOL unit = units.FindFirst(ofUnits); unit; unit = units.FindNext(ofUnits))
        {
            // Port-only (Redux HD): not a script the map maker wrote, whatever its name: another map's units may run it too.
            if (units.m_BrainFile.CompareNoCase(ordersScriptOf(name)) == 0)
            {
                files.push_back(scripts + units.m_BrainFile + ".abl");
                break;
            }
        }
    }

    // The ground last: the list goes by it, and what's left can be deleted from there.
    for (const char* extension : EDITOR_MAP_FILE_EXTENSIONS)
    {
        files.push_back(data + "Terrain\\" + name + extension);
    }

    std::ranges::stable_partition(files, [](const CString& file) { return file.Right(4).CompareNoCase(".elv") != 0; });
    std::erase_if(files, [](const CString& file) { return FileStamp::of(file) == FileStamp{}; });
    std::vector<EditorSaveFile> toDelete;
    std::ranges::transform(files, std::back_inserter(toDelete), [](const CString& file)
                           { return EditorSaveFile{.path = file, .how = EditorFileWrite::Replaced}; });
    std::optional<CString> kept = FirstUnwritable(toDelete);

    if (!kept.has_value())
    {
        // Two rows can name one file, which is gone the second time.
        const auto stays = std::ranges::find_if(
            files, [](const CString& file) { return DeleteFile(file) == FALSE && FileStamp::of(file) != FileStamp{}; });
        kept = stays != files.end() ? std::optional(*stays) : std::nullopt;
    }

    if (kept.has_value())
    {
        CString message;
        message.Format(NOT_DELETED, static_cast<LPCTSTR>(*kept));
        AfxMessageBox(message, MB_OK | MB_ICONEXCLAMATION);
        return false;
    }

    deleteOwnFiles(name, {});

    for (BOOL found = rows.FindFirst(ofMission); found; found = rows.FindNext(ofMission))
    {
        // (The schema ties the mission's other rows to its own.)
        EditorMap::deleteSalvage(database, rows.m_MissionID);
        rows.Delete();
    }

    return true;
}
