#include "stdafx.h"
#include "MapDocument.h"
#include "MapDocumentFiles.h"
#include "DialogTheme.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "GameFiles.h"
#include "MapName.h"
#include "MissionFile.h"
#include "MissionRecordSet.h"
#include "platform/MCWindows1252.h"
#include "resource.h"

#include <algorithm>
#include <map>
#include <string>
#include <utility>

// A map opened with its mission: from the mission's text (Port-only, Redux HD: MissionTextFile.h), or from the database
// as 1998's editor did (0x0044ca30, 0x0044d3d0); the maps there are to open; and what another program wrote of the open
// one.

namespace
{
    /// <summary>The maps' folder in the game folder, and the file every map has.</summary>
    constexpr std::string_view TERRAIN_FOLDER = "data\\terrain";
    constexpr std::string_view ELEVATIONS_EXTENSION = ".elv";
    /// <summary>The working files of the cell display (MapDocument::workingPath), which aren't maps.</summary>
    constexpr std::string_view WORKING_FILE = "working";
    constexpr char WORKING_MARK = '~';
    /// <summary>Asked before Save As writes over a mission's text that has no map yet.</summary>
    constexpr const char* TEXT_WITHOUT_MAP = "%s is there already, without a map.\n\nReplace it with this mission's?";
    /// <summary>
    /// "Couldn't open the %s file." (0xe006; the resource extractor named it after MFC's id of the same value).
    /// </summary>
    constexpr UINT IDS_COULDNT_OPEN_FILE = AFX_IDS_APP_ID;

    /// <summary>A mission the database keeps.</summary>
    struct MissionRow
    {
        CString name;
        bool match = false;
    };

    /// <summary>The database's missions by their names in lower case.</summary>
    std::map<CString, MissionRow> missionRows(DaoDatabase& database)
    {
        std::map<CString, MissionRow> rows;
        MissionRecordSet missions(&database);
        missions.Open(dbOpenDynaset, nullptr, 0);

        for (; !missions.IsEOF(); missions.MoveNext())
        {
            CString key = missions.m_MissionName;
            key.MakeLower();
            rows.try_emplace(key, MissionRow{.name = missions.m_MissionName, .match = missions.m_Multiplayer != FALSE});
        }

        return rows;
    }

    /// <summary>Says <paramref name="message"/> under the editor's name.</summary>
    /// <returns>The answer.</returns>
    int ask(const CString& message, UINT style)
    {
        CString title;
        title.LoadString(IDS_MCEDITOR);
        return showMessageBox(message, title, style);
    }
}

std::vector<MapListing> MapDocument::listMaps()
{
    const GameFiles files(dataPath);
    const std::map<CString, MissionRow> rows = missionRows(database);
    std::vector<MapListing> maps;

    for (const std::string& name : files.looseNames(TERRAIN_FOLDER, ELEVATIONS_EXTENSION))
    {
        if (name == WORKING_FILE || name.find(WORKING_MARK) != std::string::npos)
        {
            continue;
        }

        // A loose file by one of the game's names stands in for the game's map: the Save box refuses those names too.
        MapListing listing{.name = name.c_str(), .own = !isGameMapName(name.c_str())};

        if (const std::optional<std::string> text = readMissionText(listing.name); text.has_value())
        {
            listing.match = MCReadMission(*text).Mission.Kind == MCMissionKind::Match;
        }
        else if (const auto row = rows.find(listing.name); row != rows.end())
        {
            listing.match = row->second.match;
        }

        maps.push_back(std::move(listing));
    }

    for (const std::string& name : files.archivedNames(TERRAIN_FOLDER, ELEVATIONS_EXTENSION))
    {
        if (std::ranges::none_of(maps, [&name](const MapListing& map) { return map.name == name.c_str(); }))
        {
            maps.push_back({.name = name.c_str()});
        }
    }

    return maps;
}

bool MapDocument::openMission(const CString& name, bool match)
{
    try
    {
        CString key = name;
        key.MakeLower();
        const std::map<CString, MissionRow> rows = missionRows(database);
        const auto row = rows.find(key);
        const bool hasRow = row != rows.end();
        // The name as it was saved.
        const CString mission = hasRow ? row->second.name : name;
        const std::optional<std::string> text = readMissionText(mission);
        const MCMissionReading reading = text.has_value() ? MCReadMission(*text) : MCMissionReading{};
        const bool read = text.has_value() && reading.Mistakes.empty();

        if (read)
        {
            match = reading.Mission.Kind == MCMissionKind::Match;
        }
        else if (hasRow)
        {
            match = row->second.match;
        }

        const CString fitPath = dataPath + "Data\\Terrain\\" + mission + FIT_EXTENSION;

        if (!openMap(fitPath, match))
        {
            return false;
        }

        // EB-139 fixed: the original names the document before its map opens, so when the map's files were missing the
        // mission still open was saved over the one chosen.
        SetTitle(mission);

        if (FileStamp::of(fitPath) != FileStamp{})
        {
            nameDocument(fitPath);
        }

        forgetRecoveryCopies();
        missionText.text = text.value_or(std::string());
        bool result = true;

        if (!text.has_value() || !putText(reading))
        {
            result = !hasRow || row->second.match != match || map->loadMission(database, mission);
        }

        showEditor(match);
        return result;
    }
    catch (DaoException* e)
    {
        CString message;
        message.Format(IDS_THE_MISSION_LOAD_FAILED, static_cast<const char*>(e->m_strDescription));
        ask(message, MB_OK);
        e->Delete();
        return false;
    }
}

bool MapDocument::openMapAlone(const CString& name, bool match)
{
    if (!openMap(dataPath + "Data\\Terrain\\" + name + FIT_EXTENSION, match))
    {
        return false;
    }

    CString title;
    title.LoadString(AFX_IDS_UNTITLED);
    SetTitle(title);
    forgetRecoveryCopies();
    showEditor(match);
    return true;
}

bool MapDocument::putText(const MCMissionReading& reading)
{
    missionText.mistakes = reading.Mistakes.empty() ? mistakesOnMap(*map, reading) : reading.Mistakes;

    if (!missionText.mistakes.empty())
    {
        return false;
    }

    putMission(*map, reading.Mission);
    return true;
}

CString MapDocument::missionName() const
{
    return m_strPathName.IsEmpty() ? CString() : mapNameOf(withoutExtension(m_strPathName));
}

bool MapDocument::mayReplaceText(const CString& name)
{
    const std::optional<std::string> onDisk = readMissionText(name);

    // Under another name, the Save box asked about that name's map: a text written before its map is asked about here.
    if (missionName().CompareNoCase(name) != 0)
    {
        const CString fit = dataPath + "Data\\Terrain\\" + name + FIT_EXTENSION;
        CString question;
        question.Format(TEXT_WITHOUT_MAP, static_cast<LPCTSTR>(name + MISSION_TEXT_SUFFIX));
        return !onDisk.has_value() || FileStamp::of(fit) != FileStamp{} ||
               ask(question, MB_YESNO | MB_ICONQUESTION) == IDYES;
    }

    const bool changed = onDisk.has_value() && *onDisk != missionText.text;

    if (!changed && missionText.mistakes.empty())
    {
        return true;
    }

    CString question;
    question.Format(changed ? IDS_MISSION_TEXT_CHANGED : IDS_MISSION_TEXT_MISTAKEN,
                    static_cast<LPCTSTR>(name + MISSION_TEXT_SUFFIX));
    return ask(question, MB_YESNO | MB_ICONQUESTION) == IDYES;
}

std::array<FileStamp, 3> MapDocument::fileStamps() const
{
    if (m_strPathName.IsEmpty())
    {
        return {};
    }

    const CString base = withoutExtension(m_strPathName);
    return {FileStamp::of(base + ELEVATIONS_EXTENSION.data()), FileStamp::of(base + ".obj"),
            FileStamp::of(missionTextPath(mapNameOf(base)))};
}

void MapDocument::noteFiles()
{
    _stamps = fileStamps();
}

bool MapDocument::changedOnDisk()
{
    if (map == nullptr || m_strPathName.IsEmpty())
    {
        return false;
    }

    const std::array<FileStamp, 3> now = fileStamps();

    if (now == _stamps)
    {
        return false;
    }

    if (now != _changedStamps)
    {
        _changedStamps = now;
        return false;
    }

    // A file that's gone is written again by the next save.
    for (size_t i = 0; i + 1 < now.size(); i++)
    {
        if (now[i] != _stamps[i] && now[i] != FileStamp{})
        {
            return true;
        }
    }

    if (now.back() == _stamps.back() || now.back() == FileStamp{})
    {
        return false;
    }

    if (readMissionText(missionName()) != missionText.text)
    {
        return true;
    }

    _stamps = now;
    return false;
}

bool MapDocument::takeFromDisk()
{
    const CString name = missionName();
    const std::array<FileStamp, 3> now = fileStamps();
    const std::optional<std::string> text = readMissionText(name);

    if (now[0] == _stamps[0] && now[1] == _stamps[1] && text.has_value())
    {
        const MCMissionReading reading = MCReadMission(*text);
        std::vector<MCTextMistake> mistakes = reading.Mistakes;

        if (mistakes.empty() && (reading.Mission.Kind == MCMissionKind::Match) == map->isMatchMap())
        {
            mistakes = mistakesOnMap(*map, reading);
        }

        if (!mistakes.empty())
        {
            missionText = {.text = *text, .mistakes = std::move(mistakes)};
            _stamps = now;
            _edits++;
            return false;
        }
    }

    // One that doesn't open is said once.
    _stamps = now;
    return openMission(name, map->isMatchMap());
}

void MapDocument::keepOverDisk()
{
    missionText = {.text = readMissionText(missionName()).value_or(std::string())};

    // One with mistakes is asked about before a save writes over it, as when the map opened with it.
    if (!missionText.text.empty())
    {
        missionText.mistakes = MCReadMission(missionText.text).Mistakes;
        _edits++;
    }

    noteFiles();
}
