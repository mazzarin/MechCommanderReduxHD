#include "stdafx.h"
#include "MapDocument.h"
#include "MapDocumentFiles.h"
#include "DialogTheme.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "FinishedMaps.h"
#include "GameFiles.h"
#include "MapName.h"
#include "MissionFile.h"
#include "MissionKind.h"
#include "MissionRecordSet.h"
#include "MissionScriptText.h"
#include "OwnScript.h"
#include "QuietSave.h"
#include "platform/MCWindows1252.h"
#include "resource.h"

#include "abl/MCAblIncludes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <expected>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

// A map opened with its mission: from the mission's text (Port-only, Redux HD: MissionTextFile.h), or from the database
// as 1998's editor did (0x0044ca30, 0x0044d3d0); the maps there are to open; and what another program wrote of the open
// one.

namespace
{
    /// <summary>The maps' folder in the game folder, and the file every map has.</summary>
    constexpr std::string_view TERRAIN_FOLDER = "data\\terrain";
    constexpr std::string_view ELEVATIONS_EXTENSION = ".elv";
    constexpr const char* OBJECTS_EXTENSION = ".obj";
    constexpr const char* BUILDINGS_EXTENSION = ".bdg";
    constexpr std::string_view OLD_WORKING_FILE = "working";
    /// <summary>After the name of a finished map's mission that isn't on the map, as its files don't read.</summary>
    constexpr const char* READ_BACK_FAILED = "'s mission couldn't be read from its files. The map is open without it.";
    /// <summary>Asked before Save As writes over a mission's text that has no map yet.</summary>
    constexpr const char* TEXT_WITHOUT_MAP = "%s is there already, without a map.\n\nReplace it with this mission's?";
    /// <summary>Said of a save whose briefing would go over another mission's.</summary>
    constexpr const char* ANOTHERS_BRIEFING = "%s is the briefing of %s. Save %s under another name.";
    /// <summary>
    /// Asked before Save As replaces the map maker's own script of another mission with this one's, and before the script of
    /// the map it saves over runs in a mission that has none.
    /// </summary>
    constexpr const char* ANOTHER_SCRIPT = "%s is there already, with another script.\n\nReplace it with %s?";
    constexpr const char* SCRIPT_OF_REPLACED = "%s, the script of the map you replace, will run in this mission too.";
    /// <summary>Said of a mission without its text whose last save was a Quick Save: the game's files are older.</summary>
    constexpr const char* LOST_QUICK_SAVE = "This mission has a Quick Save that is newer than its last full save. The "
                                            "editor cannot read it without the text "
                                            "file of the mission. You see the mission as the last full save made it.";
    /// <summary>Said of a save that would go over what starts another map maker's mission.</summary>
    constexpr const char* TAKEN_LAUNCH =
        "%s starts a different mission, by a different map maker. Save this map by a different name.";
    /// <summary>Said of a save whose units' orders would go over a script that somebody wrote.</summary>
    constexpr const char* TAKEN_ORDERS_SCRIPT =
        "%s.abl is a script that the editor didn't write, and this mission's orders need that name. Give the script "
        "another name.";
    /// <summary>Said of a map that isn't opened, as the map command writes it.</summary>
    constexpr const char* MAP_WRITTEN_BY_ANOTHER =
        "Another program is writing %s. Open it again when that has finished.";
    /// <summary>Said of a save that isn't made, as what it would write over is newer than its questions.</summary>
    constexpr const char* CHANGED_MEANWHILE = "Another program changed %s while the save waited. Nothing was saved: "
                                              "save again to choose whose changes stay.";
    /// <summary>
    /// "Couldn't open the %s file." (0xe006; the resource extractor named it after MFC's id of the same value).
    /// </summary>
    constexpr UINT IDS_COULDNT_OPEN_FILE = AFX_IDS_APP_ID;

    /// <summary>"A", "A and B", "A, B and C".</summary>
    CString listOf(const std::vector<CString>& names)
    {
        CString all = names.front();

        for (size_t i = 1; i < names.size(); i++)
        {
            all += (i + 1 < names.size() ? ", " : " and ") + names[i];
        }

        return all;
    }

    /// <summary>A mission the database keeps.</summary>
    struct MissionRow
    {
        CString name;
        bool match = false;
        CString script;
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
            rows.try_emplace(key, MissionRow{.name = missions.m_MissionName,
                                             .match = missions.m_Multiplayer != FALSE,
                                             .script = missions.m_ScriptFileName});
        }

        return rows;
    }

    /// <summary>
    /// The files of the finished mission on the ground <paramref name="ground"/>: room file <paramref name="room"/>'s, or
    /// with none named the one of the ground's own name; none when there is no such mission. Where a match map and a solo
    /// mission have the name, it's the one <paramref name="isMatch"/> says.
    /// </summary>
    std::optional<FinishedMap> finishedMission(const GameFiles& files, const CString& ground, const std::string& room,
                                               bool isMatch)
    {
        const std::string file = room.empty() ? std::string(ground.GetString()) : room;

        for (const bool kind : {isMatch, !isMatch})
        {
            if (std::optional<FinishedMap> finished = finishedMapOfKind(files, file, kind);
                finished.has_value() && ground.CompareNoCase(finished->Terrain.c_str()) == 0)
            {
                return finished;
            }
        }

        return std::nullopt;
    }

    /// <summary>
    /// Whether the ground <paramref name="name"/>, which has no mission, is what an earlier editor wrote of a map without a
    /// name as it showed its cells: a full save of a map alone writes the buildings' file too.
    /// </summary>
    bool isOldWorkingFile(const GameFiles& files, const std::string& name)
    {
        return name == OLD_WORKING_FILE &&
               !files.isLoose(std::format("{}\\{}{}", TERRAIN_FOLDER, name, BUILDINGS_EXTENSION));
    }

    /// <summary>The tiles of a side of the ground <paramref name="name"/>, by how long the file of its heights is.</summary>
    int32_t tilesOf(const GameFiles& files, const std::string& name)
    {
        // Two words a tile, after a short start.
        constexpr double TILE_BYTES = 8.0;
        const std::optional<size_t> size =
            files.sizeOf(std::format("{}\\{}{}", TERRAIN_FOLDER, name, ELEVATIONS_EXTENSION));
        return static_cast<int32_t>(std::sqrt(static_cast<double>(size.value_or(0)) / TILE_BYTES));
    }

    /// <summary>Where the text of the mission <paramref name="name"/> is in the game's folder.</summary>
    std::string missionTextOf(const std::string& name)
    {
        return "data\\missions\\" + name + MISSION_TEXT_SUFFIX;
    }

    /// <summary>
    /// The text of the mission <paramref name="name"/> where the game has it packed with its finished files: in its Maps
    /// folder, or in its own archives, as a map of its own made in the editor. None when they came without it, as a .dpk's
    /// and those of 1998's maps, or it has mistakes: they alone have the mission then.
    /// </summary>
    std::optional<std::string> packedText(const GameFiles& files, const std::string& name)
    {
        const std::string path = missionTextOf(name);
        const std::string played = "data\\missions\\" + name + FIT_EXTENSION;
        // The game plays a mission loose in its folder over a packed one of its name, whose text isn't that one's.
        const auto bytes = files.isLoose(played) ? std::nullopt : files.read(path);

        if (!bytes.has_value())
        {
            return std::nullopt;
        }

        std::string text(bytes->begin(), bytes->end());
        return MCReadMission(text).Mistakes.empty() ? std::optional(std::move(text)) : std::nullopt;
    }

    /// <summary>What to say of a file of a script's that a copy of its map is made without.</summary>
    std::string noteOfMissing(std::string_view file)
    {
        return std::format("The script uses the file \"{}\", which is missing. Your copy will not have it.", file);
    }

    /// <summary>
    /// What to say of the files that <paramref name="script"/>, the map maker's own, includes and a copy of the map won't
    /// have, and of those they include: only an added map has them, or nothing does.
    /// </summary>
    std::vector<std::string> notesOfIncluded(const GameFiles& files, const std::vector<uint8_t>& script)
    {
        std::vector<std::string> notes;
        std::vector<std::string> paths;
        const auto addIncluded = [&paths](const std::vector<uint8_t>& bytes)
        {
            for (std::string& path : MCAblIncludes(std::string(bytes.begin(), bytes.end()), MISSIONS_FOLDER))
            {
                std::ranges::replace(path, '/', '\\');

                if (std::ranges::none_of(paths,
                                         [&path](const std::string& other) { return lowerOf(path) == lowerOf(other); }))
                {
                    paths.push_back(std::move(path));
                }
            }
        };

        addIncluded(script);

        for (size_t i = 0; i < paths.size(); i++)
        {
            // Copied: more are added on the way.
            const std::string path = paths[i];

            if (const std::optional<std::vector<uint8_t>> bytes = files.read(path); !bytes.has_value())
            {
                notes.push_back(noteOfMissing(path));
            }
            else
            {
                if (!files.isLoose(path) && !files.isArchived(path))
                {
                    notes.push_back(std::format(
                        "The script uses the file \"{}\", which only the added map has. Your copy will not have it.",
                        path));
                }

                addIncluded(*bytes);
            }
        }

        return notes;
    }

    /// <summary>Adds to <paramref name="maps"/> the ground <paramref name="ground"/> with each of its finished missions.</summary>
    void addFinished(std::vector<MapListing>& maps, const MapListing& ground, auto&& missions)
    {
        for (const FinishedListing& mission : missions)
        {
            MapListing listing = ground;
            listing.title = mission.Title;
            listing.room = mission.Room;
            listing.match = mission.Files.IsMatch;
            maps.push_back(std::move(listing));
        }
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
    // The finished missions of each ground, and the ground of each by its room file or its save, and its kind.
    std::multimap<std::string, FinishedListing> finished;
    std::map<std::pair<std::string, bool>, std::string> grounds;
    const auto addMissions = [&finished, &grounds](std::vector<FinishedListing> missions)
    {
        for (FinishedListing& mission : missions)
        {
            std::string ground = lowerOf(mission.Files.Terrain);
            grounds.emplace(std::pair(mission.Room, mission.Files.IsMatch), ground);
            finished.emplace(std::move(ground), std::move(mission));
        }
    };

    addMissions(finishedMaps(files));
    addMissions(finishedSoloMissions(files));

    std::vector<MapListing> maps;

    for (const std::string& name : files.looseNames(TERRAIN_FOLDER, ELEVATIONS_EXTENSION))
    {
        if (name.contains(WORKING_MARK))
        {
            continue;
        }

        // A loose file by one of the game's names stands in for the game's map: the Save box refuses those names too.
        MapListing listing{.name = name.c_str(), .own = !isGameMapName(name.c_str()), .tiles = tilesOf(files, name)};

        if (const std::optional<std::string> text = readMissionText(listing.name); text.has_value())
        {
            listing.match = MCReadMission(*text).Mission.Kind == MCMissionKind::Match;
        }
        else if (const auto row = rows.find(listing.name); row != rows.end())
        {
            listing.match = row->second.match;
        }
        else if (const auto [first, last] = finished.equal_range(name); first != last)
        {
            addFinished(maps, listing, std::ranges::subrange(first, last) | std::views::values);
            continue;
        }
        else if (isOldWorkingFile(files, name))
        {
            continue;
        }

        maps.push_back(std::move(listing));
    }

    const auto isListed = [&maps](const std::string& name)
    { return std::ranges::contains(maps, CString(name.c_str()), &MapListing::name); };

    for (const std::string& name : files.archivedNames(TERRAIN_FOLDER, ELEVATIONS_EXTENSION))
    {
        if (isListed(name))
        {
            continue;
        }

        MapListing listing{.name = name.c_str(), .tiles = tilesOf(files, name)};

        if (const auto [first, last] = finished.equal_range(name); first != last)
        {
            addFinished(maps, listing, std::ranges::subrange(first, last) | std::views::values);
        }
        else
        {
            maps.push_back(std::move(listing));
        }
    }

    // Each by its package's own name, as the game's lists show it.
    for (const AddedMap& added : files.addedMaps())
    {
        const std::string& file = added.facts.File;
        const bool isMatch = added.facts.Kind == MCMapPackage::MCKind::Match;
        const auto named = grounds.find(std::pair(file, isMatch));
        // One that CHOOSE MAP leaves out isn't among them.
        const std::optional<FinishedMap> left =
            named == grounds.end() ? finishedMapOfKind(files, file, isMatch) : std::nullopt;
        // Its mission names the one it is on: a .dpk may have another's heights too.
        const std::string ground = named != grounds.end() ? named->second
                                   : left.has_value()     ? lowerOf(left->Terrain)
                                                          : added.ground;

        if (isListed(file) || isListed(ground))
        {
            continue;
        }

        const bool hasMission =
            isMatch || files.isAdded(missionTextOf(file)) || named != grounds.end() || left.has_value();
        maps.push_back({.name = ground.c_str(),
                        .title = MCWindows1252::BytesOf(added.facts.Name).value_or(std::string()),
                        .room = ground == file ? std::string() : file,
                        .added = true,
                        .match = hasMission ? std::optional(isMatch) : std::nullopt,
                        .tiles = tilesOf(files, ground)});
    }

    std::map<std::string, size_t> titles;

    for (const MapListing& map : maps)
    {
        titles[map.title]++;
    }

    for (MapListing& map : maps)
    {
        map.sharesTitle = titles[map.title] > 1;
    }

    // The map maker's own first; each by the name it shows. As std::string: a tuple compares two CStrings by where they are.
    const auto order = [](const MapListing& map)
    {
        CString shown = map.shown().c_str();
        shown.MakeLower();
        return std::tuple(!map.own, std::string(shown.GetString()), std::string(map.name.GetString()), map.room);
    };

    std::ranges::sort(maps, {}, order);
    return maps;
}

bool MapDocument::openMission(const CString& name, bool match, const std::string& room)
{
    try
    {
        // Its text is read before its ground: both of one save.
        const std::optional<MapTurn> turn = turnToRead(name);

        if (!turn.has_value())
        {
            return false;
        }

        CString key = name;
        key.MakeLower();
        const std::map<CString, MissionRow> rows = missionRows(database);
        const auto row = rows.find(key);
        // One chosen by its room file is the finished map's, whatever else has its ground's name.
        const bool hasRow = room.empty() && row != rows.end();
        // The name as it was saved.
        const CString mission = hasRow ? row->second.name : name;
        const GameFiles files(dataPath);
        const CString textPath = missionTextPath(mission);
        std::optional<std::string> text = room.empty() ? readMissionText(mission) : std::nullopt;

        // The rows alone have no events: opened from them, the next save would leave the events out of the text.
        if (room.empty() && !text.has_value() && isFileUnread(textPath))
        {
            CString message;
            message.Format(IDS_COULDNT_OPEN_FILE, static_cast<LPCTSTR>(textPath));
            ask(message, MB_OK);
            return false;
        }

        const bool isLooseText = text.has_value();

        if (room.empty() && !isLooseText)
        {
            text = packedText(files, mission.GetString());
        }

        // A finished map has its mission in the files the game plays, or in the text beside them, if it has one. So has a
        // solo mission whose text is gone: its rows don't have its events, its own part, or the units an objective names.
        const bool isSoloOfRows = hasRow && !row->second.match;
        std::optional<FinishedMap> finished = text.has_value() || (hasRow && !isSoloOfRows)
                                                  ? std::nullopt
                                                  : finishedMission(files, mission, room, isSoloOfRows ? false : match);

        // The match map of the name is another mission.
        if (isSoloOfRows && finished.has_value() && finished->IsMatch)
        {
            finished.reset();
        }

        const std::string played = finished.has_value() ? finished->Script : std::string(mission.GetString());

        if (finished.has_value())
        {
            text = packedText(files, finished->Mission);
            finished = text.has_value() ? std::nullopt : std::move(finished);
        }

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

        match = finished.has_value() ? finished->IsMatch : match;
        const CString fitPath = dataPath + "Data\\Terrain\\" + mission + FIT_EXTENSION;
        // One on another map's ground has no files to save over yet: those of the ground's name are the other mission's.
        const bool isAnothers = !room.empty() && mission.CompareNoCase(room.c_str()) != 0;
        const bool hasFiles = !isAnothers && FileStamp::of(fitPath) != FileStamp{};
        // A packed map's own script is packed as its mission is, by the name its script includes it by: without it, a save
        // under another name would leave it out of the mission.
        const bool isPackedText = text.has_value() && !isLooseText;
        const OwnPart ownPart = ownPartOf(readerOf(files), played);
        const std::string scriptPath = "Data\\Missions\\" + ownPart.file;
        const bool isPartThere = isFileName(ownPart.file) && files.sizeOf(scriptPath).has_value();
        const bool isPacked = (!hasFiles || isPackedText || finished.has_value()) && isPartThere;
        std::optional<std::vector<uint8_t>> script = isPacked ? files.read(scriptPath) : std::nullopt;

        if (isPacked && !script.has_value())
        {
            CString message;
            message.Format(IDS_COULDNT_OPEN_FILE, static_cast<LPCTSTR>(dataPath + scriptPath.c_str()));
            ask(message, MB_OK);
            return false;
        }

        if (!openMap(fitPath, match))
        {
            return false;
        }

        // EB-139 fixed: the original names the document before its map opens, so when the map's files were missing the
        // mission still open was saved over the one chosen.
        SetTitle(isAnothers ? CString(room.c_str()) : mission);
        _scriptAsOpened = std::move(script);

        if (hasFiles)
        {
            nameDocument(fitPath);
        }

        forgetRecoveryCopies();
        missionText.text = text.value_or(std::string());
        bool result = true;

        if (!text.has_value() || !putText(reading))
        {
            result =
                finished.has_value() || !hasRow || row->second.match != match || map->loadMission(database, mission);

            // A packed text that names what isn't there has the mission the game plays beside it.
            if (isPackedText && !hasRow)
            {
                finished = finishedMission(files, mission, room, match);
                missionText = finished.has_value() ? OpenMissionText() : missionText;
            }
        }

        if (finished.has_value())
        {
            if (std::optional<MissionReadBack> back = readMissionBack(*map, database, *finished, readerOf(files));
                back.has_value())
            {
                readBackNotes = std::move(back->Notes);
                isScriptLost = back->IsScriptLost;

                if (back->OwnPart.has_value())
                {
                    _scriptAsOpened.emplace(back->OwnPart->begin(), back->OwnPart->end());

                    // The file it is in already is the map maker's to change while the map is open.
                    if (hasFiles)
                    {
                        nameDocument(fitPath);
                    }
                }

                if (isSoloOfRows && FileStamp::of(QuickOrdersPath(row->second.script)) != FileStamp{})
                {
                    readBackNotes->insert(readBackNotes->begin(), LOST_QUICK_SAVE);
                }
            }
            else
            {
                ask(CString(finished->Mission.c_str()) + READ_BACK_FAILED, MB_OK | MB_ICONWARNING);
            }
        }

        if (finished.has_value())
        {
            _openedBy = isAnothers ? CString(room.c_str()) : mission;
        }

        if (finished.has_value() || isPackedText)
        {
            map->finishedDropZones = missionOf(*map).DropZones;
        }

        if (isPackedText && !finished.has_value() && ownPart.isNamed && !isPartThere)
        {
            // Reading the files back, above, says so of any file of the script's.
            readBackNotes = {noteOfMissing(ownPart.file)};
        }

        if (_scriptAsOpened.has_value())
        {
            for (std::string& note : notesOfIncluded(files, *_scriptAsOpened))
            {
                // None at all is a map whose mission isn't read back, with nothing to say of it.
                (readBackNotes.has_value() ? *readBackNotes : readBackNotes.emplace()).push_back(std::move(note));
            }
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
    const std::optional<MapTurn> turn = turnToRead(name);

    if (!turn.has_value() || !openMap(dataPath + "Data\\Terrain\\" + name + FIT_EXTENSION, match))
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

std::optional<MapTurn> MapDocument::turnToRead(const CString& name)
{
    // Nobody writes the game's own.
    if (isGameMapName(name))
    {
        return MapTurn();
    }

    const std::optional<MapTurn> turn =
        takeMapTurn(name, isOnlyRead ? std::chrono::milliseconds::zero() : std::chrono::milliseconds(WINDOW_TURN_WAIT));

    if (!turn.has_value() && isOnlyRead)
    {
        return MapTurn();
    }

    if (!turn.has_value())
    {
        CString message;
        message.Format(MAP_WRITTEN_BY_ANOTHER, static_cast<LPCTSTR>(name));
        ask(message, MB_OK | MB_ICONWARNING);
        return std::nullopt;
    }

    return putBackCutShort(name) ? turn : std::nullopt;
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

    // One changed since it was read was asked about with the ground (mayReplaceFiles).
    if (missionText.mistakes.empty() || (onDisk.has_value() && *onDisk != missionText.text))
    {
        return true;
    }

    CString question;
    question.Format(IDS_MISSION_TEXT_MISTAKEN, static_cast<LPCTSTR>(name + MISSION_TEXT_SUFFIX));
    return ask(question, MB_YESNO | MB_ICONQUESTION) == IDYES;
}

std::array<FileStamp, 3> MapDocument::fileStamps() const
{
    return m_strPathName.IsEmpty() ? std::array<FileStamp, 3>() : stampsOf(withoutExtension(m_strPathName));
}

std::array<FileStamp, 3> MapDocument::stampsOf(const CString& base)
{
    return {FileStamp::of(base + ELEVATIONS_EXTENSION.data()), FileStamp::of(base + OBJECTS_EXTENSION),
            FileStamp::of(missionTextPath(mapNameOf(base)))};
}

bool MapDocument::mayReplaceFiles(bool withMission)
{
    constexpr const char* EXTENSIONS[] = {ELEVATIONS_EXTENSION.data(), OBJECTS_EXTENSION};
    const std::array<FileStamp, 3> now = fileStamps();
    std::vector<CString> changed;

    for (size_t i = 0; i < std::size(EXTENSIONS); i++)
    {
        // One that's gone is written again.
        if (now[i] != _stamps[i] && now[i] != FileStamp{})
        {
            changed.push_back(missionName() + EXTENSIONS[i]);
        }
    }

    if (const std::optional<std::string> text = withMission ? readMissionText(missionName()) : std::nullopt;
        text.has_value() && *text != missionText.text)
    {
        changed.push_back(missionName() + MISSION_TEXT_SUFFIX);
    }

    if (changed.empty())
    {
        return true;
    }

    CString question;
    question.Format(IDS_MISSION_TEXT_CHANGED, static_cast<LPCTSTR>(listOf(changed)));
    return ask(question, MB_YESNO | MB_ICONQUESTION) == IDYES;
}

bool MapDocument::isAsAsked(const CString& base, const std::array<FileStamp, 3>& asked, bool withMission)
{
    constexpr const char* ENDINGS[] = {ELEVATIONS_EXTENSION.data(), OBJECTS_EXTENSION, MISSION_TEXT_SUFFIX};
    const std::array<FileStamp, 3> now = stampsOf(base);
    std::vector<CString> changed;

    for (size_t i = 0; i < (withMission ? now.size() : now.size() - 1); i++)
    {
        // One that's gone is written again.
        if (now[i] != asked[i] && now[i] != FileStamp{})
        {
            changed.push_back(mapNameOf(base) + ENDINGS[i]);
        }
    }

    if (!changed.empty())
    {
        CString message;
        message.Format(CHANGED_MEANWHILE, static_cast<LPCTSTR>(listOf(changed)));
        SayOfSave(message);
    }

    return changed.empty();
}

bool MapDocument::mayTakeBriefings(const CString& name)
{
    const std::optional<BriefingOwner> other = briefingOfAnother(database, name, map->isMatchMap());

    if (other.has_value())
    {
        CString message;
        message.Format(ANOTHERS_BRIEFING, static_cast<LPCTSTR>(other->file), static_cast<LPCTSTR>(other->mission),
                       static_cast<LPCTSTR>(name));
        ask(message, MB_OK | MB_ICONWARNING);
    }

    return !other.has_value();
}

std::expected<std::optional<std::vector<uint8_t>>, CString> MapDocument::ownScript() const
{
    if (missionName().IsEmpty())
    {
        return _scriptAsOpened;
    }

    const CString path = ownScriptPath(missionName());
    std::optional<std::vector<uint8_t>> script = FileBytes(path);

    if (!script.has_value() && isFileUnread(path))
    {
        return std::unexpected(path);
    }

    // Save Map Only names the map without writing its script, which its mission's next save then does.
    return _scriptAsOpened.has_value() ? _scriptAsOpened : script;
}

bool MapDocument::mayTakeOwnScript(const CString& name)
{
    const CString from = missionName();
    const std::optional<std::vector<uint8_t>> there = FileBytes(ownScriptPath(name));

    if ((from.CompareNoCase(name) == 0 && !_scriptAsOpened.has_value()) || !there.has_value())
    {
        return true;
    }

    // One that can't be read stops the save as it's written.
    const std::optional<std::vector<uint8_t>> own = ownScript().value_or(std::nullopt);
    const CString file = name + OWN_SCRIPT_SUFFIX;
    CString question;

    if (own.has_value())
    {
        question.Format(ANOTHER_SCRIPT, static_cast<LPCTSTR>(file),
                        static_cast<LPCTSTR>((from.IsEmpty() ? GetTitle() : from) + OWN_SCRIPT_SUFFIX));
        return own == there || ask(question, MB_YESNO | MB_ICONQUESTION) == IDYES;
    }

    // One without a map was written for this mission.
    question.Format(SCRIPT_OF_REPLACED, static_cast<LPCTSTR>(file));
    return FileStamp::of(dataPath + "Data\\Terrain\\" + name + FIT_EXTENSION) == FileStamp{} ||
           ask(question, MB_OKCANCEL | MB_ICONQUESTION) != IDCANCEL;
}

bool MapDocument::mayTakeLaunch(const CString& name)
{
    if (_openedBy.CompareNoCase(name) == 0 || !isLaunchOfAnother(name, map->isMatchMap()))
    {
        return true;
    }

    const CString path = launchFilesOf(name, map->isMatchMap()).front();
    CString message;
    message.Format(TAKEN_LAUNCH, static_cast<LPCTSTR>(path.Mid(path.ReverseFind('\\') + 1)));
    ask(message, MB_OK | MB_ICONWARNING);
    return false;
}

bool MapDocument::mayWriteOrdersScript(const CString& name)
{
    const bool may = map->mayWriteOrdersScript(name);

    if (!may)
    {
        CString message;
        message.Format(TAKEN_ORDERS_SCRIPT, static_cast<LPCTSTR>(ordersScriptOf(name)));
        ask(message, MB_OK | MB_ICONWARNING);
    }

    return may;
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

    // Opened again now, it could be half written, and taken for whole.
    if (!takeMapTurn(missionName(), std::chrono::milliseconds::zero()).has_value())
    {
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
    const std::optional<MapTurn> turn = takeMapTurn(name, WINDOW_TURN_WAIT);

    // It is written once more: the next look finds the change again.
    if (!turn.has_value())
    {
        return false;
    }

    const bool isWhole = putBackCutShort(name);
    const std::array<FileStamp, 3> now = fileStamps();

    // The change was a save cut short, and is gone; or it can't be, which is said once.
    if (!isWhole || now == _stamps)
    {
        _stamps = now;
        return false;
    }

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

void MapDocument::keepOverDiskAsOf(const FileStamp& copied)
{
    keepOverDisk();

    for (FileStamp& stamp : _stamps)
    {
        if (copied != FileStamp{} && stamp != FileStamp{} && stamp.written > copied.written)
        {
            stamp = {};
        }
    }

    if (_stamps.back() == FileStamp{})
    {
        missionText = {};
    }
}
