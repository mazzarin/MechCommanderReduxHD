#include "stdafx.h"
#include "MissionWriteBack.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "DaoDatabase.h"
#include "EditorFiles.h"
#include "EditorPath.h"
#include "FitAbl.h"
#include "MapDocumentFiles.h"
#include "MissionEvents.h"
#include "MissionRecordSet.h"
#include "MissionScriptText.h"
#include "MultiMap.h"
#include "Objective.h"
#include "QuietSave.h"

namespace
{
    /// <summary>
    /// The folder the mission is written in, in the game folder, with the program's number after it: another editor may be
    /// doing the same. And the folders of it a save writes to.
    /// </summary>
    const char* const WRITE_FOLDER = "\\Teditor\\ReadBack";
    const char* const SAVE_FOLDERS[] = {"\\Data\\Missions\\Warriors", "\\Data\\Savegame", "\\Teditor"};
    const char* const EDITOR_FOLDER = "\\Teditor";
    const char* const MISSION_FOLDER = "\\Data\\Missions";
    /// <summary>What a match map's save reads: the mission database, and its room file's template.</summary>
    const char* const DATABASE_FILE = "\\Teditor\\FitAbl.db";
    const char* const ROOM_TEMPLATE = "\\Teditor\\MPK.txt";
    constexpr UINT ERROR_TEXT_SIZE = 0x100;

    /// <summary>
    /// A game folder with what a save needs, that the editor works in while it lives (EditorDataPath); it goes with all in
    /// it.
    /// </summary>
    class WriteFolder
    {
    public:
        WriteFolder()
            : _gameFolder(EditorDataPath())
            , _folder(_gameFolder + WRITE_FOLDER + std::to_string(GetCurrentProcessId()).c_str())
        {
            // One a crash left, of a program that had the same number.
            remove();
            std::error_code error;

            for (const char* const name : SAVE_FOLDERS)
            {
                std::filesystem::create_directories(filePath(_folder + name), error);
            }

            for (const char* const name : {DATABASE_FILE, ROOM_TEMPLATE})
            {
                _isWhole = CopyFileA(_gameFolder + name, _folder + name, FALSE) != FALSE && _isWhole;
            }

            // What a save looks up of the game's own, as the numbers of the parts to salvage, isn't in it.
            SetEditorDataPath(_folder, _gameFolder);
        }

        ~WriteFolder()
        {
            SetEditorDataPath(_gameFolder);
            remove();
        }

        WriteFolder(const WriteFolder&) = delete;
        WriteFolder& operator=(const WriteFolder&) = delete;

        /// <summary>Whether everything a save needs is in it.</summary>
        bool isWhole() const { return _isWhole; }
        const CString& path() const { return _folder; }

        /// <summary>The mission's files in it.</summary>
        WrittenMission files() const
        {
            WrittenMission written;
            const std::filesystem::path root = filePath(_folder);
            std::error_code error;

            for (const auto& entry : std::filesystem::recursive_directory_iterator(filePath(_folder + "\\Data"), error))
            {
                if (!entry.is_regular_file(error))
                {
                    continue;
                }

                std::string name = lowerOf(entry.path().lexically_relative(root).generic_string());
                std::ranges::replace(name, '/', '\\');
                std::ifstream file(entry.path(), std::ios::binary);
                written.files[name].assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            }

            return written;
        }

    private:
        void remove() const
        {
            // One that can't go stays: nothing reads it.
            std::error_code error;
            std::filesystem::remove_all(filePath(_folder), error);
        }

        CString _gameFolder;
        CString _folder;
        bool _isWhole = true;
    };

    /// <summary>While it lives, the FIT's and the script's writer says what it has to say to <see cref="said"/>.</summary>
    struct WriterLog
    {
        WriterLog() { Vb::SetMessageLog(&said); }
        ~WriterLog() { Vb::SetMessageLog(nullptr); }
        WriterLog(const WriterLog&) = delete;
        WriterLog& operator=(const WriterLog&) = delete;

        std::vector<CString> said;
    };

    /// <summary>Writes a mission's rows, and what goes with them, in a database: whether it did.</summary>
    using RowsWriter = std::function<bool(DaoDatabase&)>;

    /// <summary>A map's briefings, which a save makes a space where they are empty: as they were, once it goes.</summary>
    class KeptBriefings
    {
    public:
        explicit KeptBriefings(MultiMap& map) : _map(map), _team1(map.missionText), _team2(map.clanText) {}

        ~KeptBriefings()
        {
            _map.missionText = _team1;
            _map.clanText = _team2;
        }

        KeptBriefings(const KeptBriefings&) = delete;
        KeptBriefings& operator=(const KeptBriefings&) = delete;

    private:
        MultiMap& _map;
        MissionText _team1;
        MissionText _team2;
    };

    /// <summary>
    /// The number of mission <paramref name="name"/>'s row that <paramref name="save"/> writes in <paramref name="folder"/>'s
    /// database; none when it writes none.
    /// </summary>
    std::optional<short> writeRows(const CString& folder, const CString& name, const RowsWriter& save)
    {
        DaoDatabase rows;
        rows.Open(folder + EDITOR_FOLDER + "\\" + FITABL_DATABASE);
        // It isn't kept: its rows needn't reach the disk.
        rows.Execute("PRAGMA synchronous = OFF");
        DaoTransaction transaction(rows);

        if (!save(rows))
        {
            return std::nullopt;
        }

        transaction.Commit();
        MissionRecordSet missions(&rows);
        missions.Open(dbOpenDynaset, nullptr, 0);
        return missions.FindFirst("[MissionName] = '" + name + "'")
                   ? std::optional(static_cast<short>(missions.m_MissionID))
                   : std::nullopt;
    }

    /// <summary>
    /// The files of mission <paramref name="name"/> that <paramref name="save"/> and then its FIT's and script's writer
    /// write, once <paramref name="tell"/> has told that what it needs; or why they can't.
    /// </summary>
    std::expected<WrittenMission, std::string> writeApart(const CString& name, const RowsWriter& save,
                                                          const std::function<void(FitAbl&)>& tell)
    {
        const QuietSave quiet;
        const WriteFolder folder;
        WriterLog log;

        if (!folder.isWhole())
        {
            return std::unexpected(std::format("{} can't be made", folder.path().GetString()));
        }

        try
        {
            const std::optional<short> id = writeRows(folder.path(), name, save);
            const CString missions = folder.path() + MISSION_FOLDER;
            const CString editor = folder.path() + EDITOR_FOLDER;
            FitAbl writer;
            tell(writer);

            if (!id.has_value() || !writer.WriteMissionFITFile(missions, editor, FITABL_DATABASE, *id) ||
                !writer.WriteMissionScript(missions, editor, FITABL_DATABASE, *id))
            {
                return std::unexpected(log.said.empty() ? std::string("its mission doesn't save")
                                                        : std::string(log.said.front().GetString()));
            }
        }
        catch (CException* exception)
        {
            char error[ERROR_TEXT_SIZE] = {};
            exception->GetErrorMessage(error, sizeof(error));
            exception->Delete();
            return std::unexpected(std::string(error));
        }

        return folder.files();
    }

    std::expected<WrittenMission, std::string> writeScriptsWith(EditorMap& map, const CString& name,
                                                                const OwnScript& own)
    {
        const std::set<std::string> known = namesUnitsKnow(map);
        return writeApart(
            name, [&](DaoDatabase& rows) { return map.saveRows(rows, name, MissionSave::Full); },
            [&](FitAbl& writer) { tellWriter(writer, map, own, known); });
    }
}

GameFileReader WrittenMission::reader() const
{
    return [this](std::string_view path) -> std::optional<std::vector<uint8_t>>
    {
        const auto found = files.find(lowerOf(path));
        return found != files.end() ? std::optional(found->second) : std::nullopt;
    };
}

std::expected<WrittenMission, std::string> writeMissionBack(EditorMap& map)
{
    if (!map.isMatchMap())
    {
        return std::unexpected("it isn't a match map");
    }

    auto& match = static_cast<MultiMap&>(map);
    const KeptBriefings briefings(match);
    CString name(WrittenMission::NAME);
    return writeApart(
        name, [&](DaoDatabase& rows) { return match.saveMission(rows, name, MissionSave::Full); },
        [&match](FitAbl& writer)
        {
            writer.ordersTold = match.ordersTold;
            writer.buildingLooks = buildingLooksOf(match);
        });
}

void tellWriter(FitAbl& writer, EditorMap& map, const OwnScript& own, const std::set<std::string>& known)
{
    writer.objectiveTargets = map.objectiveTargetIds();
    writer.musicTrack = map.musicTrack;
    writer.namesForUnits = namesForUnits(map, known);
    // The own script gives those to the units itself.
    std::erase_if(writer.namesForUnits,
                  [&own](const auto& named) { return own.shared.contains(lowerOf(named.first)); });
    std::vector<std::string> taken = own.words;
    std::ranges::transform(writer.namesForUnits, std::back_inserter(taken), &std::pair<std::string, int32_t>::first);
    writer.events = eventsScriptOf(map, taken);
    writer.ordersTold = map.ordersTold;
    writer.hasJoiningUnits = map.hasJoiningUnits();
    writer.capturable = partsToCapture(map);
    writer.allowedLater = partsAllowedLater(map);
    writer.takenSides = sidesOfTaken(map);
    writer.buildingLooks = buildingLooksOf(map);
    writer.ownScript = own;
    writer.scriptedObjectives.clear();
    int32_t number = 0;

    for (const Objective* const objective : map.objectives)
    {
        if (!map.isMatchMap() && (own.passes || own.endsPasses) && objective->isByScript &&
            objective->type == OBJECTIVE_BY_EVENTS)
        {
            writer.scriptedObjectives.insert(number);
        }

        number++;
    }
}

std::expected<WrittenMission, std::string> writeScripts(EditorMap& map, const CString& name)
{
    // Of the game's folder, before the editor works in another.
    return writeScriptsWith(map, name, ownScriptOf(name));
}

std::expected<WrittenMission, std::string> writeScripts(EditorMap& map, const std::optional<std::string>& ownPart)
{
    std::expected<WrittenMission, std::string> written =
        writeScriptsWith(map, WrittenMission::NAME, ownPart.has_value() ? ownScriptOfText(*ownPart) : OwnScript());

    if (written.has_value() && ownPart.has_value())
    {
        const std::string path = std::string(MISSIONS_FOLDER) + WrittenMission::NAME + OWN_SCRIPT_SUFFIX;
        written->files[lowerOf(path)].assign(ownPart->begin(), ownPart->end());
    }

    return written;
}
