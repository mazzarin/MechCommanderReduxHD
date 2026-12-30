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
#include "SaveBackup.h"
#include "UnitRecord.h"
#include "mission/MCOrdersScript.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <string_view>
#include <vector>

namespace
{
    /// <summary>Port-only (Redux HD): said of what keeps its map from being deleted.</summary>
    constexpr const char* NOT_DELETED = "Couldn't delete %s. The map is still in the list.";
    /// <summary>Port-only (Redux HD): said of a map that the map command writes.</summary>
    constexpr const char* MAP_WRITTEN_BY_ANOTHER =
        "Another program is writing %s. Nothing was deleted: delete it again when that has finished.";
    constexpr UINT ERROR_TEXT_SIZE = 0x100;

    void say(const char* format, const CString& name)
    {
        CString message;
        message.Format(format, static_cast<LPCTSTR>(name));
        AfxMessageBox(message, MB_OK | MB_ICONEXCLAMATION);
    }

    CString filterOf(const CString& name)
    {
        CString filter;
        filter.Format("[MissionName] = '%s'", static_cast<LPCTSTR>(name));
        return filter;
    }

    /// <summary>
    /// Whether the script at <paramref name="path"/>, named as a save names one of a mission's orders, is a save's. One that
    /// can't be read may be: it keeps its map from being deleted.
    /// </summary>
    bool isWrittenBySave(const CString& path)
    {
        const std::optional<std::vector<uint8_t>> script = FileBytes(path);
        return !script.has_value() || std::string_view(reinterpret_cast<const char*>(script->data()), script->size())
                                          .starts_with(MCOrdersScriptMark);
    }

    /// <summary>The files of the map <paramref name="name"/> and its mission that are there, the ground's own last.</summary>
    std::vector<CString> filesOf(DaoDatabase& database, const CString& name)
    {
        const CString data = EditorDataPath() + "\\Data\\";
        const CString missions = data + "Missions\\";
        const CString scripts = missions + "Warriors\\";
        const std::optional<bool> kind = isMatchMission(database, name);
        std::vector<CString> files;

        for (const char* suffix : EDITOR_MISSION_FILE_SUFFIXES)
        {
            files.push_back(missions + name + suffix);
        }

        for (const bool isMatch : {true, false})
        {
            // The original deletes NAME.txt, isNAME.txt and cNAME.txt whichever kind it is: cross.txt with the mission
            // ross.
            if (kind.value_or(isMatch) == isMatch)
            {
                std::ranges::move(ownBriefingsOf(database, name, isMatch), std::back_inserter(files));
            }

            std::ranges::move(ownLaunchFilesOf(name, isMatch), std::back_inserter(files));
        }

        files.push_back(missionTextPath(name));
        files.push_back(ownScriptPath(name));
        std::ranges::move(ownFilesThere(name), std::back_inserter(files));

        // A campaign called the same keeps what its packages are known by.
        if (!keptExpansion(name).has_value())
        {
            files.push_back(mapPackPath(name));
        }

        MissionRecordSet rows(&database);
        rows.Open(dbOpenDynaset, nullptr, 0);
        UnitRecord units(&database);
        units.Open(dbOpenDynaset, nullptr, 0);
        const CString ofMission = filterOf(name);

        for (BOOL found = rows.FindFirst(ofMission); found; found = rows.FindNext(ofMission))
        {
            files.push_back(scripts + rows.m_ScriptFileName + ".fit");
            files.push_back(QuickOrdersPath(rows.m_ScriptFileName));
            // The original looks the units up by the first mission's id for every mission of the name.
            CString ofUnits;
            ofUnits.Format("[MissionID] = %ld", rows.m_MissionID);

            for (BOOL unit = units.FindFirst(ofUnits); unit; unit = units.FindNext(ofUnits))
            {
                // Port-only (Redux HD): not a script the map maker wrote, whatever its name: another map's units may run it
                // too.
                if (const CString script = scripts + units.m_BrainFile + ".abl";
                    units.m_BrainFile.CompareNoCase(ordersScriptOf(name)) == 0 && isWrittenBySave(script))
                {
                    files.push_back(script);
                    break;
                }
            }
        }

        // The ground last: the list goes by it, and what's left can be deleted from there.
        for (const char* extension : EDITOR_MAP_FILE_EXTENSIONS)
        {
            files.push_back(data + "Terrain\\" + name + extension);
        }

        std::ranges::stable_partition(files,
                                      [](const CString& file) { return file.Right(4).CompareNoCase(".elv") != 0; });
        std::erase_if(files, [](const CString& file) { return FileStamp::of(file) == FileStamp{}; });
        return files;
    }

    /// <summary>The first of <paramref name="files"/> that can't be deleted.</summary>
    std::optional<CString> firstKept(const std::vector<CString>& files)
    {
        std::vector<EditorSaveFile> toDelete;
        std::ranges::transform(files, std::back_inserter(toDelete), [](const CString& file)
                               { return EditorSaveFile{.path = file, .how = EditorFileWrite::Replaced}; });
        return FirstUnwritable(toDelete);
    }

    /// <summary>Deletes <paramref name="files"/>.</summary>
    /// <returns>The first that stays.</returns>
    std::optional<CString> deleteFiles(const std::vector<CString>& files)
    {
        // Two rows can name one file, which is gone the second time.
        const auto stays = std::ranges::find_if(
            files, [](const CString& file) { return DeleteFile(file) == FALSE && FileStamp::of(file) != FileStamp{}; });
        return stays != files.end() ? std::optional(*stays) : std::nullopt;
    }

    void deleteRows(DaoDatabase& database, const CString& name)
    {
        MissionRecordSet rows(&database);
        rows.Open(dbOpenDynaset, nullptr, 0);
        const CString ofMission = filterOf(name);

        for (BOOL found = rows.FindFirst(ofMission); found; found = rows.FindNext(ofMission))
        {
            // (The schema ties the mission's other rows to its own.)
            EditorMap::deleteSalvage(database, rows.m_MissionID);
            rows.Delete();
        }
    }

    /// <summary>
    /// Port-only (Redux HD): deletes the rows of the missions called <paramref name="name"/> and <paramref name="files"/>.
    /// When one of them stays, all the rows do; the files, whose copies are in <paramref name="backup"/>, are the caller's
    /// to put back.
    /// </summary>
    /// <returns>What couldn't be deleted.</returns>
    std::optional<CString> deleteAll(DaoDatabase& database, const CString& name, const std::vector<CString>& files,
                                     SaveBackup& backup)
    {
        try
        {
            DaoTransaction transaction(database);
            deleteRows(database, name);
            std::optional<CString> kept = deleteFiles(files);

            if (!kept.has_value())
            {
                kept = backup.settle();
            }

            // Last: a delete cut short before this leaves rows without a map, which the list doesn't show and a new map
            // called so takes over. The other way round the map would be back without its mission.
            if (!kept.has_value())
            {
                transaction.Commit();
            }

            return kept;
        }
        catch (CException* exception)
        {
            char error[ERROR_TEXT_SIZE];
            exception->GetErrorMessage(error, sizeof(error));
            exception->Delete();
            return name + " (" + error + ")";
        }
    }
}

bool deleteMap(DaoDatabase& database, const CString& name)
{
    const std::optional<MapTurn> turn = takeMapTurn(name, WINDOW_TURN_WAIT);

    if (!turn.has_value())
    {
        say(MAP_WRITTEN_BY_ANOTHER, name);
        return false;
    }

    if (!putBackCutShort(name))
    {
        return false;
    }

    const std::vector<CString> files = filesOf(database, name);
    std::optional<CString> kept = firstKept(files);

    if (!kept.has_value())
    {
        SaveBackup backup(name);
        kept = backup.take(files);

        if (!kept.has_value())
        {
            kept = deleteAll(database, name, files, backup);

            if (!kept.has_value())
            {
                backup.drop();
                return true;
            }

            backup.putBack();
        }
    }

    say(NOT_DELETED, *kept);
    return false;
}
