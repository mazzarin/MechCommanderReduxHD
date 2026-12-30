#include "stdafx.h"
#include "EditorMap.h"
#include "DialogTheme.h"
#include "ControlLink.h"
#include "DaoDatabase.h"
#include "DropZoneRecord.h"
#include "EditorObject.h"
#include "EditorPath.h"
#include "LookOutPtRecord.h"
#include "MapOverlay.h"
#include "MapProblems.h"
#include "MissionEvents.h"
#include "MissionForce.h"
#include "MissionKind.h"
#include "MissionRecordSet.h"
#include "MissionScriptText.h"
#include "MissionStock.h"
#include "MoverObject.h"
#include "MultiMap.h"
#include "Objective.h"
#include "ObjectiveMainRecord.h"
#include "ObjectiveRecord.h"
#include "ObjectLibrary.h"
#include "OwnScript.h"
#include "Parameter.h"
#include "QuietSave.h"
#include "SalvageRecord.h"
#include "StructureLink.h"
#include "StructureRecord.h"
#include "TileLibrary.h"
#include "UnitBrain.h"
#include "UnitRecord.h"
#include "lib/packet.h"
#include "mission/MCOrdersScript.h"
#include "mission/MCUnitEquipment.h"
#include "resource.h"
#include "EditorFiles.h"
#include "network/MCMapNeeds.h"
#include "network/MCMapUnits.h"

#include <algorithm>
#include <expected>
#include <ranges>
#include <set>
#include <sstream>
#include <string>

// The mission's records and files (0x00458d50, 0x004598e0, 0x0045ab80, 0x0045b450, 0x00470a90, 0x00471990,
// 0x0047de60): the NewMissions row, the units with the warrior FIT, the structures and their links, the objectives,
// the drop zones, the campaign file and the save game.

namespace
{
    /// <summary>The filter of a mission's rows.</summary>
    const char* const MISSION_ID_FILTER = "[MissionID] = %ld";
    /// <summary>The filter of a mission's row by its name.</summary>
    const char* const MISSION_NAME_FILTER = "[MissionName] = '%s'";
    /// <summary>The filter of a structure's row.</summary>
    const char* const STRUCTURE_FILTER = "[MissionID] = %d AND [Block] = %d AND [Vertex] = %d AND [Number] = %d";
    /// <summary>The building type a captureable structure's new Structure row gets on a match map.</summary>
    const char* const CAPTURE_BUILDING_TYPE = "Mech Bay";
    /// <summary>What starts such a structure's identifier in a solo mission, where it has no type.</summary>
    const char* const CAPTURE_NAME = "Building";
    /// <summary>A structure's identifier: its building type, block, vertex and number.</summary>
    const char* const STRUCTURE_IDENTIFIER = "%s_%03ld%03ld%03ld";
    /// <summary>The tile set string offset of the GTiles set (whose missions are on Garotte).</summary>
    inline constexpr int32_t GTILES_OFFSET = 0x32;
    /// <summary>What a mission's name takes for its script's (its warriors' orders file's).</summary>
    const char* const SCRIPT_FILE_SUFFIX = "Params";
    /// <summary>Port-only (Redux HD): what a script's file ends in.</summary>
    const char* const SCRIPT_EXTENSION = ".abl";
    /// <summary>A unit's facing in degrees: 90 a frame, from 45.</summary>
    inline constexpr int32_t FRAME_DEGREES = 90;
    inline constexpr int32_t FIRST_FRAME_DEGREES = 45;
    /// <summary>A new drop zone's formation and spacing.</summary>
    const char* const DROP_ZONE_FORMATION = "Diamond";
    inline constexpr long DROP_ZONE_SPACING = 1;
    /// <summary>An objective's TimeLeft when it has no time limit of its own.</summary>
    inline constexpr float NO_TIME_LIMIT = -1.0f;
    /// <summary>The name a structure whose class has none is identified by.</summary>
    const char* const UNLINKED_TURRET = "UnlinkedTurret";
    /// <summary>The save's working files, in the current folder, and the packet file's line for no file.</summary>
    const char* const SAVE_WORK_FILE = "sol.tmp";
    const char* const RESPONSE_FILE = "work.rsp";
    const char* const NULL_ENTRY = "<NULL>";
    /// <summary>The longest line of the response file.</summary>
    inline constexpr int32_t RESPONSE_LINE_SIZE = 0xfe;
    /// <summary>A save game's packets: its text, then the player's inventory.</summary>
    inline constexpr size_t SAVE_PACKETS = 2;

    /// <summary>The game folder the editor works in (the original's Paths\DataPath).</summary>
    CString dataPath()
    {
        return EditorDataPath();
    }

    /// <summary>The folder of the units' orders and scripts.</summary>
    CString warriorsFolder()
    {
        return dataPath() + "\\Data\\Missions\\Warriors\\";
    }

    /// <summary>The file the orders of the units of the mission whose script is <paramref name="scriptName"/> are in.</summary>
    CString ordersPathOf(const CString& scriptName)
    {
        return warriorsFolder() + scriptName + ".fit";
    }

    /// <summary>
    /// Port-only (Redux HD): the script a full save of mission <paramref name="name"/> writes for its units' orders.
    /// </summary>
    CString ordersScriptPathOf(const CString& name)
    {
        return warriorsFolder() + ordersScriptOf(name) + SCRIPT_EXTENSION;
    }

    /// <summary>
    /// Port-only (Redux HD): whether a save writes the orders of <paramref name="unit"/> in the mission's own script: those
    /// no brain of 1998's can do, and those of a unit that goes for repairs, focuses its fire or gets others from events
    /// (<paramref name="given"/>), or that are about a unit that joins the player. One that runs the map maker's own script
    /// has none.
    /// </summary>
    bool isOrderedByScript(EditorMap& map, const MoverObject& unit, const std::vector<MCScriptGivenOrders>& given)
    {
        return unit.script.empty() && unit.brain != nullptr &&
               (unit.brain->isScripted() || !given.empty() || unit.repairsAt > 0 || unit.focusFire ||
                isAboutJoiningUnit(map, *unit.brain));
    }

    /// <summary>
    /// Port-only (Redux HD): writes the script of <paramref name="units"/> as <paramref name="path"/>; without any, the
    /// one an earlier save wrote goes.
    /// </summary>
    void writeOrdersScript(const CString& path, const std::vector<MCScriptUnitOrders>& units,
                           const std::vector<MCScriptPlace>& waysOut, const std::optional<MCOrdersTold>& told)
    {
        if (!units.empty())
        {
            FileOut script(static_cast<LPCTSTR>(path));
            script << MCOrdersScript(units, waysOut, told);
            script.close();

            if (!script)
            {
                ThrowCannotWrite(path);
            }

            return;
        }

        std::string first;

        {
            FileIn script(static_cast<LPCTSTR>(path));
            std::getline(script, first);
        }

        // One of the map maker's own by that name stays.
        if (first.starts_with(MCOrdersScriptMark) && DeleteFileA(path) == FALSE)
        {
            ThrowCannotWrite(path);
        }
    }

    /// <summary>A solo mission's dispatch text.</summary>
    CString dispatchPathOf(const CString& name)
    {
        return dataPath() + "\\Data\\Missions\\" + briefingFilesOf(name, false).front();
    }

    /// <summary>
    /// A solo mission's campaign file. Port: in the game's folder, as the save's others; the original's is in the current
    /// one, which is the same unless something changed it.
    /// </summary>
    CString campaignPathOf(const CString& name)
    {
        return dataPath() + "\\Data\\Missions\\campaign" + name + ".fit";
    }

    /// <summary>A solo mission's save game, <paramref name="name"/>.sol.</summary>
    CString soloSavePathOf(const CString& name)
    {
        return dataPath() + "\\Data\\Savegame\\" + name + ".sol";
    }

    /// <summary>Adds a mission's own files to those a save writes.</summary>
    void addOwnFiles(std::vector<EditorSaveFile>& files, const std::vector<OwnFile>& own)
    {
        std::ranges::transform(own, std::back_inserter(files), [](const OwnFile& file)
                               { return EditorSaveFile{.path = file.path, .how = EditorFileWrite::Shared}; });
    }

    /// <summary>The objectives of <paramref name="map"/> that refer to <paramref name="mover"/>, by their index, in order.</summary>
    std::vector<int32_t> objectivesNaming(EditorMap& map, const MoverObject& mover)
    {
        std::vector<int32_t> naming;
        int32_t index = 0;

        for (Objective* objective : map.objectives)
        {
            if (objective->referencesObject(mover, map))
            {
                naming.push_back(index);
            }

            index++;
        }

        return naming;
    }

    /// <summary>
    /// <paramref name="map"/>'s units as MCGroupUnits takes them, in their order: each one's side and the objectives that
    /// refer to it.
    /// </summary>
    std::vector<MCUnitToGroup> unitsToGroup(EditorMap& map)
    {
        std::vector<MCUnitToGroup> units;

        for (const EditorObject* object : map.movers)
        {
            const auto& mover = static_cast<const MoverObject&>(*object);
            units.push_back({.Side = map.isMatchMap() ? mover.side : mover.sideInMission(),
                             .Objectives = objectivesNaming(map, mover),
                             .Kept = map.isMatchMap() ? std::nullopt : mover.keptPlace,
                             .IsVehicle = objectIdClass(mover.id) != OBJECT_CLASS_MECH});
        }

        return units;
    }

    /// <summary><paramref name="units"/> in the groups <paramref name="places"/> has them in, as the mission lists them.</summary>
    std::vector<MCUnitSlot> slotsOf(const std::vector<MCUnitToGroup>& units, const std::vector<MCUnitPlace>& places)
    {
        std::vector<MCUnitSlot> slots;

        for (size_t unit = 0; unit < units.size(); unit++)
        {
            slots.push_back({.Side = units[unit].Side, .Group = places[unit].Group, .Role = places[unit].Role});
        }

        return slots;
    }

    /// <summary>
    /// The bytes of the files <paramref name="responseName"/> lists, a line each; none for a blank line or "<NULL>".
    /// Port: throws, naming it, on a file it can't read whole, or that's empty.
    /// </summary>
    std::vector<std::vector<uint8_t>> listedFiles(const char* responseName)
    {
        File response;

        if (response.open(responseName, READ, 50) != NO_ERR)
        {
            ThrowCannotRead(responseName);
        }

        std::vector<std::vector<uint8_t>> files(response.getNumLines());

        for (std::vector<uint8_t>& bytes : files)
        {
            char line[0x100] = {};
            response.readLine(reinterpret_cast<uint8_t*>(line), RESPONSE_LINE_SIZE);

            if (line[0] == '\0' || std::strncmp(line, NULL_ENTRY, std::strlen(NULL_ENTRY)) == 0)
            {
                continue;
            }

            File source;

            if (source.open(line, READ, 50) != NO_ERR)
            {
                ThrowCannotRead(line);
            }

            bytes.resize(source.fileSize());

            if (bytes.empty() ||
                source.read(bytes.data(), static_cast<int32_t>(bytes.size())) != static_cast<int32_t>(bytes.size()))
            {
                ThrowCannotRead(line);
            }
        }

        return files;
    }

    /// <summary>
    /// Writes <paramref name="packets"/>, LZ packed, as the packet file at <paramref name="path"/>; whether each was
    /// written. What closing it writes isn't known until it's read back (<see cref="holdsPackets"/>).
    /// </summary>
    bool writePackets(const CString& path, std::vector<std::vector<uint8_t>>& packets)
    {
        PacketFile file;

        if (file.create(path) != NO_ERR)
        {
            return false;
        }

        file.reserve(static_cast<int32_t>(packets.size()), 1);
        bool whole = true;

        for (size_t i = 0; i < packets.size(); i++)
        {
            // The bytes written: none when the packet couldn't be.
            whole = file.writePacket(static_cast<int32_t>(i), packets[i].data(),
                                     static_cast<int32_t>(packets[i].size()), STORAGE_TYPE_LZD) > 0 &&
                    whole;
        }

        file.close();
        return whole;
    }

    /// <summary>
    /// Whether the packet file at <paramref name="path"/> reads back as <paramref name="packets"/>, its checksum right.
    /// </summary>
    bool holdsPackets(const CString& path, const std::vector<std::vector<uint8_t>>& packets)
    {
        PacketFile file;

        if (file.open(path) != NO_ERR || file.getNumPackets() != static_cast<int32_t>(packets.size()))
        {
            return false;
        }

        for (size_t i = 0; i < packets.size(); i++)
        {
            if (PacketBytes(file, static_cast<int32_t>(i)) != packets[i])
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>
    /// Builds save game <paramref name="packetName"/> from the two files <paramref name="responseName"/> lists, a line
    /// each (the game's makepak): each file's bytes, LZ packed, as the packet of its line.
    /// </summary>
    /// <remarks>
    /// 0x0047de60. EB-119 fixed: when the list doesn't open or the packet file can't be made, the original prints a
    /// fatal error to the (missing) console and exits the editor; the port throws, naming the file. Port: the files are
    /// all read first, and the packet file is written beside the old one, which it replaces once it's whole; the original
    /// emptied the old one first, and left out a file it couldn't read, or that was empty, without a word. A list without
    /// both files, as one cut short by a read that failed, stops the save too.
    /// </remarks>
    void buildPacketFile(const char* responseName, const CString& packetName)
    {
        std::vector<std::vector<uint8_t>> packets = listedFiles(responseName);

        if (packets.size() != SAVE_PACKETS ||
            std::ranges::any_of(packets, [](const auto& bytes) { return bytes.empty(); }))
        {
            ThrowCannotRead(responseName);
        }

        const CString newName = packetName + NEW_FILE_SUFFIX;

        if (!writePackets(newName, packets) || !holdsPackets(newName, packets) ||
            MoveFileExA(newName, packetName, MOVEFILE_REPLACE_EXISTING) == FALSE)
        {
            DeleteFileA(newName);
            ThrowCannotWrite(packetName);
        }
    }

    /// <summary>The save's working files, deleted once it's written or has failed.</summary>
    struct SaveWorkFiles
    {
        SaveWorkFiles() = default;
        SaveWorkFiles(const SaveWorkFiles&) = delete;
        SaveWorkFiles& operator=(const SaveWorkFiles&) = delete;

        ~SaveWorkFiles()
        {
            DeleteFileA(RESPONSE_FILE);
            DeleteFileA(SAVE_WORK_FILE);
        }
    };

    /// <summary>
    /// Reports a database error while writing a structure (string 0xe012) and deletes it.
    /// </summary>
    void reportStructureError(DaoException* e)
    {
        CString format;
        format.LoadString(IDS_COULDNT_ADD_THE_STRUCTURE);
        CString text;
        text.Format(format, static_cast<LPCTSTR>(e->m_strDescription));
        SayOfSave(text);
        e->Delete();
    }

    /// <summary>Port: says a database error while writing the mission's rows (its description) and deletes it.</summary>
    void reportDatabaseError(DaoException* e)
    {
        SayOfSave(e->m_strDescription);
        e->Delete();
    }

    /// <summary>Deletes the rows of <paramref name="records"/> that <paramref name="filter"/> finds.</summary>
    void deleteRows(DaoRecordset& records, const CString& filter)
    {
        records.Open(dbOpenDynaset, nullptr, 0);

        for (BOOL found = records.FindFirst(filter); found; found = records.FindNext(filter))
        {
            records.Delete();
        }
    }
}

std::vector<char> EditorMap::readTemplate(const CString& path)
{
    CFile file;

    if (!file.Open(path, CFile::modeRead | CFile::shareDenyNone))
    {
        ThrowDaoException("Couldn't open " + path + ".");
    }

    const auto length = static_cast<size_t>(file.GetLength());
    std::vector<char> text(length + 1);
    file.Read(text.data(), static_cast<UINT>(length));
    file.Close();
    return text;
}

void EditorMap::closeWritten(FILE* file, const CString& path)
{
    const bool written = std::fflush(file) == 0 && std::ferror(file) == 0;

    if (std::fclose(file) != 0 || !written)
    {
        ThrowCannotWrite(path);
    }
}

bool EditorMap::saveUnits(DaoDatabase& database, long missionId, MissionSave save)
{
    try
    {
        CString filter;
        filter.Format(MISSION_ID_FILTER, missionId);
        deleteSalvage(database, missionId);
        StructureRecord structures(&database);
        deleteRows(structures, filter);
        LookOutPtRecord lookouts(&database);
        deleteRows(lookouts, filter);
        // The objectives' rows go, and the recordset stays open for the new ones.
        ObjectiveMainRecord mainRows(&database);
        deleteRows(mainRows, filter);
        ObjectiveRecord scripting(&database);
        deleteRows(scripting, filter);
        UnitRecord units(&database);
        deleteRows(units, filter);

        // Port: it stops at the first row it can't write. The database may have rolled the save back by itself (a full
        // disk), and what's written after that stays, whatever becomes of the save.
        if (!writeUnits(database, missionId, save) || !writeStructures(database, missionId))
        {
            return false;
        }

        guardWarningShown = false;
        long number = 0;
        std::set<int32_t> begunSides;

        for (Objective* objective : objectives)
        {
            // An objective with a value set gets its Objectives row and its script.
            if (!objective->isSet())
            {
                continue;
            }

            mainRows.AddNew();
            // EB-176 fixed: the original wrote no time limit of an objective's own, and no resource points, whatever the
            // mission's rows had.
            mainRows.m_TimeLeft = objective->timeLimit > 0 ? static_cast<float>(objective->timeLimit) : NO_TIME_LIMIT;
            mainRows.m_ResourcePoints = objective->reward;
            mainRows.m_Priority = objective->primary ? 0 : 1;
            mainRows.m_DoNotFailIfDead = FALSE;
            mainRows.m_Alignment = objective->side;
            mainRows.m_MissionID = missionId;
            mainRows.m_Objective = number;
            mainRows.m_Description = objective->name;
            mainRows.Update();
            mainRows.MoveLast();
            // Port: a side's first has none before it to wait for, as when those are gone: it keeps its setting for an undo.
            // The original's script waits all the same, for one there isn't or the other side's last.
            const bool isFirst = begunSides.insert(objective->side).second;

            if (!objective->writeScripting(database, missionId, mainRows.m_ObjectiveID, number, *this,
                                           !isFirst && objective->afterLastAction != 0))
            {
                return false;
            }

            number++;
        }

        writeSalvage(database, missionId);
        mainRows.Close();
        return true;
    }
    catch (DaoException* e)
    {
        // Port: said, as the save stops on it (the original went on without a word).
        reportDatabaseError(e);
        return false;
    }
}

std::vector<std::vector<int32_t>> EditorMap::objectiveTargetIds()
{
    std::vector<std::vector<int32_t>> ids;

    for (const Objective* objective : objectives)
    {
        if (objective->isSet())
        {
            ids.push_back(objective->targetIds(*this));
        }
    }

    return ids;
}

bool EditorMap::writeUnits(DaoDatabase& database, long missionId, MissionSave save)
{
    // The warrior FIT is named after the mission's script.
    MissionRecordSet mission(&database);
    mission.Open(dbOpenDynaset, nullptr, 0);
    CString filter;
    filter.Format(MISSION_ID_FILTER, missionId);
    mission.FindFirst(filter);

    // Port-only (Redux HD): a match map's save names no script (the original's had no units), so its computer units'
    // orders would go to Data\Missions\Warriors\.fit; it is named as the single-player save names it.
    if (mission.m_ScriptFileName.IsEmpty() && !mission.m_MissionFileName.IsEmpty())
    {
        mission.Edit();
        mission.m_ScriptFileName = mission.m_MissionFileName + SCRIPT_FILE_SUFFIX;
        mission.Update();
    }

    std::ostringstream warriors;
    warriors << "FITini\n";

    assignForceGroups();

    // The rows and the orders, side by side; the warriors are numbered from 1 in that order. EB-134 fixed: the original
    // took each side's units in their order on the map, while the mission's writer and the load number the warriors in
    // the rows' order (each side's force groups, then roles): a unit an objective put in an earlier group than units
    // placed before it took another's orders. Port-only (Redux HD): the third side's units come first, as their rows'
    // Alignment, "Third", sorts.
    std::vector<MoverObject*> ordered;

    for (const int32_t side : MCUnitSidePasses)
    {
        const auto first = static_cast<std::ptrdiff_t>(ordered.size());

        for (EditorObject* object : movers)
        {
            auto* mover = static_cast<MoverObject*>(object);

            if (MCUnitSideOf(MCUnitAlignmentOf(mover->sideInMission())) == side)
            {
                ordered.push_back(mover);
            }
        }

        std::stable_sort(ordered.begin() + first, ordered.end(), [](const MoverObject* a, const MoverObject* b)
                         { return std::pair(a->forceGroup, a->role) < std::pair(b->forceGroup, b->role); });
    }

    // Each unit that joins the player is in the row of the place that the game puts it in.
    std::vector<MoverObject*> units = ordered;
    const auto joining =
        std::ranges::find_if(ordered, [this](const MoverObject* mover) { return isJoiningUnit(*mover); });
    const auto others = static_cast<size_t>(joining - ordered.begin());
    std::vector<bool> areVehicles;
    std::transform(joining, ordered.end(), std::back_inserter(areVehicles),
                   [](const MoverObject* mover) { return objectIdClass(mover->id) != OBJECT_CLASS_MECH; });
    const std::vector<size_t> places = MCJoiningPlaces(areVehicles);

    for (size_t i = 0; i < places.size(); i++)
    {
        units[others + i] = ordered[others + places[i]];
    }

    unitsAsWritten.assign(units.begin(), units.end());
    int32_t warrior = 0;
    std::vector<MCScriptUnitOrders> scripted;

    for (size_t row = 0; row < units.size(); row++)
    {
        MoverObject& mover = *units[row];
        const MoverObject& place = *ordered[row];

        // The type's profile, and for a mech its variant's.
        const ObjectType& type = objectLibrary->moverGroups[objectIdGroup(mover.id)].types[objectIdType(mover.id)];
        const bool isMech = objectIdClass(mover.id) == OBJECT_CLASS_MECH;
        const long profile =
            unitFileNumber(type, isMech ? std::optional(static_cast<MechObject&>(mover).variant) : std::nullopt);

        warrior++;
        UnitRecord unit(&database);
        unit.Open(dbOpenDynaset, nullptr, 0);
        unit.AddNew();
        unit.m_ActivationDelay = 0.0;
        unit.m_ActivationRadius = 0.0;
        unit.m_Active = MCUnitIsAwake(mover.entryTime) ? TRUE : FALSE;
        unit.m_Alignment = std::string(MCUnitAlignmentOf(mover.sideInMission())).c_str();
        unit.m_ForceGroup = place.forceGroup + 1;
        // Port-only (Redux HD): a unit not in play from the start, and when it comes in (1998's editor's were all in
        // play).
        unit.m_Exists = MCUnitExistsAtStart(mover.entryTime) ? TRUE : FALSE;
        unit.m_EntryTime = mover.entryTime;
        unit.m_Icon = 0.0;

        if (isMech)
        {
            unit.m_MechID = profile;
        }
        else
        {
            unit.m_VehicleID = profile;
        }

        unit.m_MissionID = missionId;
        unit.m_Role = place.role;
        int32_t x = 0;
        int32_t y = 0;
        cellToWorld(place.cellCol, place.cellRow, &x, &y);
        const MCUnitShift shift = isMatchMap() ? MCUnitShift{} : place.shift();
        unit.m_XCoordinate = x + shift.X;
        unit.m_YCoordinate = y + shift.Y;
        unit.m_MWID = mover.findPilotId(database);
        unit.m_Rotation =
            static_cast<int32_t>(objectIdFrame(place.id)) * FRAME_DEGREES + FIRST_FRAME_DEGREES + shift.Rotation;

        // Original behaviour: the path of the brain's ABL file (the data path, the brain, ".abl") is built and not
        // used.
        std::vector<MCScriptGivenOrders> given = ordersGivenTo(*this, mover);

        if (!mover.script.empty())
        {
            unit.m_BrainFile = mover.script.c_str();
            WriteScriptedWarrior(warriors, warrior);
        }
        else if (isOrderedByScript(*this, mover, given))
        {
            unit.m_BrainFile = ordersScriptOf(mission.m_MissionFileName);
            WriteScriptedWarrior(warriors, warrior);
            scripted.push_back(mover.brain->scriptOrders(*this, mover, warrior));
            scripted.back().Given = std::move(given);
        }
        else if (mover.brain != nullptr)
        {
            unit.m_BrainFile = mover.brain->brainName();
            mover.brain->write(warriors, *this, warrior);
        }

        unit.Update();
    }

    warriors << "FITend\n";
    writeTrains(database, missionId);

    // Port-only (Redux HD): the orders are numbered as the rows are, and the mission FIT that numbers the warriors is
    // written from the rows by a full save only; a Quick Save leaves the orders the last full save wrote beside it, so
    // a unit added or moved in the roster since doesn't take another's orders in play. Its own go to a file apart, which
    // the map opens with (loadAssignments) until the next full save. The last Quick Save's stay until this save's rows
    // are kept (keepOrders), as they go with the rows a save that fails puts back; that they can be replaced is checked
    // before the save (missionFiles).
    quickOrdersPath = QuickOrdersPath(mission.m_ScriptFileName);
    const CString ordersPath =
        save == MissionSave::Quick ? quickOrdersPath + NEW_FILE_SUFFIX : ordersPathOf(mission.m_ScriptFileName);
    FileOut orders(static_cast<LPCTSTR>(ordersPath));
    orders << warriors.str();
    orders.close();

    if (!orders)
    {
        // Said by saveUnits, and the save stops.
        ThrowCannotWrite(ordersPath);
    }

    ordersTold = isMatchMap() ? MCOrdersTold::Of(scripted) : std::nullopt;

    if (!keepUnreadOrders(mission.m_MissionFileName))
    {
        ThrowCannotWrite(ordersScriptPathOf(mission.m_MissionFileName) + KEPT_ORDERS_SUFFIX);
    }

    if (save == MissionSave::Full)
    {
        // With no orders to write, the file goes: not one that a unit has as its own.
        if (!scripted.empty() || !isOrdersScriptOfUnit(mission.m_MissionFileName))
        {
            writeOrdersScript(ordersScriptPathOf(mission.m_MissionFileName), scripted, waysOut, ordersTold);
        }
    }

    return true;
}

std::optional<int32_t> vehicleOfFile(DaoDatabase& database, std::string_view file)
{
    CString name(std::string(file).c_str());
    // Quoted for the filter.
    name.Replace("'", "''");
    DaoRecordset vehicles(&database);
    vehicles.Open(dbOpenDynaset, "SELECT * FROM [Vehicles]", 0);

    if (name.IsEmpty() || !vehicles.FindFirst("[FITFileName] = '" + name + "'"))
    {
        return std::nullopt;
    }

    COleVariant number = vehicles.GetFieldValue("VehicleID");
    number.ChangeType(VT_I4);
    return number.lVal;
}

void SingleMap::writeTrains(DaoDatabase& database, long missionId)
{
    std::map<int32_t, int32_t> cars;

    for (const MCMissionTrainCar& car : trainCars)
    {
        const std::optional<int32_t> vehicle = vehicleOfFile(database, car.File);

        if (!vehicle.has_value())
        {
            ThrowDaoException(std::format("The editor has no train car {}.", car.File).c_str());
        }

        UnitRecord row(&database);
        row.Open(dbOpenDynaset, nullptr, 0);
        row.AddNew();
        row.m_ActivationDelay = 0.0;
        row.m_ActivationRadius = 0.0;
        row.m_Active = TRUE;
        row.m_Alignment = std::string(MCUnitAlignment::Train).c_str();
        row.m_ForceGroup = car.Train;
        row.m_Exists = TRUE;
        row.m_EntryTime = MCUnitEntry::InPlay;
        row.m_Icon = 0.0;
        row.m_VehicleID = *vehicle;
        row.m_MissionID = missionId;
        row.m_Role = cars[car.Train]++;
        row.m_XCoordinate = car.X;
        row.m_YCoordinate = car.Y;
        row.m_MWID = 0;
        row.m_Rotation = car.Rotation;
        row.Update();
    }
}

void EditorMap::keepOrders(MissionSave save)
{
    const bool kept =
        save == MissionSave::Quick
            ? MoveFileExA(quickOrdersPath + NEW_FILE_SUFFIX, quickOrdersPath, MOVEFILE_REPLACE_EXISTING) != FALSE
            : DeleteFileA(quickOrdersPath) != FALSE || GetLastError() == ERROR_FILE_NOT_FOUND;

    if (!kept)
    {
        ThrowDaoException("Couldn't replace " + quickOrdersPath + ".");
    }
}

bool EditorMap::mayWriteOrdersScript(const CString& name)
{
    const CString path = ordersScriptPathOf(name);
    const std::vector<uint8_t> there = FileBytes(path).value_or(std::vector<uint8_t>());
    const std::string_view script(reinterpret_cast<const char*>(there.data()), there.size());
    // One that can't be read may be somebody's.
    return (script.empty() && !isFileUnread(path)) ||
           (script.starts_with(MCOrdersScriptMark) && !isOrdersScriptOfUnit(name)) ||
           std::ranges::none_of(movers,
                                [this](const EditorObject* object)
                                {
                                    const auto& unit = static_cast<const MoverObject&>(*object);
                                    return isOrderedByScript(*this, unit, ordersGivenTo(*this, unit));
                                });
}

std::optional<CString> EditorMap::keptOrdersPath(const CString& name) const
{
    const CString path = ordersScriptPathOf(name);
    const bool isUnread = unreadOrdersScripts.contains(lowerOf(static_cast<LPCTSTR>(ordersScriptOf(name)))) &&
                          FileStamp::of(path) != FileStamp{};
    return isUnread ? std::optional(path + KEPT_ORDERS_SUFFIX) : std::nullopt;
}

bool EditorMap::keepUnreadOrders(const CString& name) const
{
    const std::optional<CString> kept = keptOrdersPath(name);
    return !kept.has_value() || CopyFileA(ordersScriptPathOf(name), *kept, FALSE) != FALSE;
}

void EditorMap::takeOrdersScript(const CString& name)
{
    unreadOrdersScripts.erase(lowerOf(static_cast<LPCTSTR>(ordersScriptOf(name))));
}

bool EditorMap::isOrdersScriptOfUnit(const CString& name) const
{
    const CString script = ordersScriptOf(name);
    return std::ranges::any_of(movers,
                               [&script](const EditorObject* object)
                               {
                                   const auto& unit = static_cast<const MoverObject&>(*object);
                                   return script.CompareNoCase(unit.script.c_str()) == 0;
                               });
}

std::vector<EditorSaveFile> EditorMap::missionFiles(DaoDatabase& database, const CString& name, MissionSave save)
{
    // The script writeUnits names the orders after: a match map's row may have one of its own, which its save keeps.
    CString script = name + SCRIPT_FILE_SUFFIX;

    if (isMatchMap())
    {
        MissionRecordSet mission(&database);
        mission.Open(dbOpenDynaset, nullptr, 0);
        CString filter;
        filter.Format(MISSION_NAME_FILTER, static_cast<LPCTSTR>(name));

        if (mission.FindFirst(filter) && !mission.m_ScriptFileName.IsEmpty())
        {
            script = mission.m_ScriptFileName;
        }
    }

    const CString quickOrders = QuickOrdersPath(script);
    std::vector<EditorSaveFile> files = {
        {save == MissionSave::Quick ? quickOrders + NEW_FILE_SUFFIX : ordersPathOf(script), EditorFileWrite::Shared},
        {quickOrders, EditorFileWrite::Replaced}};

    // The units' script and own profiles go with the mission FIT that names them.
    if (const std::optional<CString> kept = keptOrdersPath(name); kept.has_value())
    {
        files.push_back({*kept, EditorFileWrite::Shared});
    }

    if (save == MissionSave::Full)
    {
        files.push_back({ordersScriptPathOf(name), EditorFileWrite::Shared});
        addOwnFiles(files, EditorMap::ownFiles(name));
    }

    return files;
}

std::vector<OwnFile> EditorMap::ownFiles(const CString& name) const
{
    return unitProfilesOf(*this, name).files;
}

bool EditorMap::isMatchMap() const
{
    return dynamic_cast<const MultiMap*>(this) != nullptr;
}

std::vector<MCUnitPlace> forceGroupsOf(EditorMap& map)
{
    const std::vector<MCUnitToGroup> units = unitsToGroup(map);
    std::vector<MCUnitPlace> places = MCGroupUnits(units, MCUnitGroups);

    // A match map's mission numbers them without the gaps this leaves, and an order that names a unit by its group and
    // role is read by the mission's numbers. A single-player mission has them as they are.
    if (map.isMatchMap())
    {
        places = MCMatchUnitPlaces(slotsOf(units, places));
    }

    return places;
}

void EditorMap::assignForceGroups()
{
    const std::vector<MCUnitPlace> places = forceGroupsOf(*this);
    auto place = places.begin();

    for (EditorObject* object : movers)
    {
        auto& mover = static_cast<MoverObject&>(*object);

        // Original behaviour: a unit no group takes keeps its group and role (32 groups a side are never all taken by
        // a map's 232 units, short of a dozen objectives naming units of one side).
        if (place->Group >= 0)
        {
            mover.forceGroup = place->Group;
            mover.role = place->Role;
        }

        ++place;
    }
}

bool EditorMap::isJoiningUnit(const MoverObject& mover) const
{
    return !isMatchMap() && mover.sideInMission() == MCMapSide::Player;
}

bool EditorMap::hasJoiningUnits() const
{
    return std::ranges::any_of(movers, [this](const EditorObject* object)
                               { return isJoiningUnit(static_cast<const MoverObject&>(*object)); });
}

int32_t EditorMap::unitPartId(const MoverObject& mover, int32_t side)
{
    std::vector<MCUnitToGroup> units = unitsToGroup(*this);
    const auto found = std::find(movers.begin(), movers.end(), &mover);

    if (found == movers.end())
    {
        return -1;
    }

    const auto index = static_cast<size_t>(std::distance(movers.begin(), found));

    if (side != mover.side)
    {
        units[index].Side = side;
    }

    return MCUnitPartIds(slotsOf(units, MCGroupUnits(units, MCUnitGroups)), isMatchMap())[index];
}

std::vector<MCScriptPlace> EditorMap::dropZonePlaces(const EditorObject& zone) const
{
    const MCDropZoneFormation formation = zone.standing();
    MCScriptPlace first;
    cellToWorld(zone.cellCol, zone.cellRow, &first.X, &first.Y);
    first.X += formation.First.X;
    first.Y += formation.First.Y;
    std::vector<MCScriptPlace> places = {first};

    for (const MCDropZone::Offset& offset : formation.Places() | std::views::take(formation.Units - 1))
    {
        places.push_back({.X = first.X + offset.X * static_cast<int32_t>(DROP_ZONE_SPACING),
                          .Y = first.Y + offset.Y * static_cast<int32_t>(DROP_ZONE_SPACING)});
    }

    return places;
}

bool EditorMap::writeDropZones(DaoDatabase& database, long missionId)
{
    DropZoneRecord zones(&database);
    CString filter;
    filter.Format(MISSION_ID_FILTER, missionId);
    deleteRows(zones, filter);

    // The other side's zones, then the player's.
    for (const int32_t side : {2, 1})
    {
        for (EditorObject* zone : dropZones)
        {
            if (zone->side != side)
            {
                continue;
            }

            zones.AddNew();
            const MCDropZoneFormation formation = zone->standing();
            const MCScriptPlace first = dropZonePlaces(*zone).front();
            zones.m_PlayerEntryPointX = first.X;
            zones.m_PlayerEntryPointY = first.Y;
            // Redux HD: 1998's "Diamond" at 0 degrees is the square that goes south; one that goes another way, or whose
            // units face another way than it was made for, is named by its own (FitAbl::writeDropZoneOffsets), and places
            // that are no square by themselves.
            const bool isDiamond = formation.Facing == 0 && formation.Square == 0;
            zones.m_Formation =
                formation.Rest.has_value() ? DropZoneRecord::formationOf(*formation.Rest)
                : isDiamond ? CString(DROP_ZONE_FORMATION)
                            : CString(std::string(MCMissionWords::Ways[static_cast<size_t>(formation.Square)]).c_str());
            zones.m_Slots = formation.Units;
            zones.m_MissionID = missionId;
            zones.m_Rotation = MCDropZone::DegreesOf(formation.Facing);
            zones.m_Spacing = DROP_ZONE_SPACING;
            zones.Update();
        }
    }

    zones.Close();
    return true;
}

bool EditorMap::writeStructureRow(StructureRecord& structures, long missionId, const EditorObject& object,
                                  int32_t objectClass)
{
    int32_t block = 0;
    int32_t vertex = 0;
    int32_t number = 0;
    structureIndex(object, &block, &vertex, &number);
    CString filter;
    filter.Format(STRUCTURE_FILTER, missionId, block, vertex, number);

    if (structures.FindFirst(filter))
    {
        structures.Edit();
    }
    else
    {
        structures.AddNew();
    }

    structures.m_Block = block;
    structures.m_Vertex = vertex;
    structures.m_Number = number;
    structures.m_BuildingType = ObjectLibrary::className(objectClass);
    // A class with no name (a turret) is identified as an unlinked turret.
    const CString name = structures.m_BuildingType.IsEmpty() ? CString(UNLINKED_TURRET) : structures.m_BuildingType;
    CString identifier;
    identifier.Format(STRUCTURE_IDENTIFIER, static_cast<LPCTSTR>(name), static_cast<long>(block),
                      static_cast<long>(vertex), static_cast<long>(number));
    identifier.Replace(' ', '_');
    structures.m_Identifier = identifier;
    structures.m_InitialDamage = 0;
    structures.m_Alignment = object.side;
    structures.m_Captured = FALSE;
    structures.m_MissionID = missionId;
    structures.m_Captureable =
        objectClass != OBJECT_CLASS_POWER_STATION && objectClass != OBJECT_CLASS_PERIMETER_ALARM ? TRUE : FALSE;
    structures.Update();
    return true;
}

long EditorMap::makeCaptureable(DaoDatabase& database, long missionId, const EditorObject& object)
{
    int32_t block = 0;
    int32_t vertex = 0;
    int32_t number = 0;
    structureIndex(object, &block, &vertex, &number);
    StructureRecord structures(&database);
    structures.Open(dbOpenDynaset, nullptr, 0);
    CString filter;
    filter.Format(STRUCTURE_FILTER, missionId, block, vertex, number);

    if (structures.FindFirst(filter))
    {
        const long structureId = structures.m_StructureID;
        structures.Edit();
        structures.m_Captureable = TRUE;
        structures.Update();
        return structureId;
    }

    structures.AddNew();
    structures.m_Block = block;
    structures.m_Vertex = vertex;
    structures.m_Number = number;
    structures.m_MissionID = missionId;
    // EB-224 fixed: the original makes one of the enemy's a 'Mech bay too, and a solo mission's script then has it among
    // the bays that its 'Mechs go to for repairs. 1998's own missions have such a building without a type, and one that
    // gives salvage too.
    const bool isBay = isMatchMap() || (object.side != MCMapSide::Team2 && object.salvage.empty());
    const char* const type = isBay ? CAPTURE_BUILDING_TYPE : "";
    structures.m_BuildingType = type;
    CString identifier;
    identifier.Format(STRUCTURE_IDENTIFIER, isBay ? type : CAPTURE_NAME, static_cast<long>(block),
                      static_cast<long>(vertex), static_cast<long>(number));
    identifier.Replace(' ', '_');
    structures.m_Identifier = identifier;
    structures.m_Alignment = object.side;
    structures.m_Captureable = TRUE;
    structures.Update();
    structures.MoveLast();
    return structures.m_StructureID;
}

void EditorMap::writeSalvage(DaoDatabase& database, long missionId)
{
    if (std::ranges::all_of(objects, [](const EditorObject* object) { return object->salvage.empty(); }))
    {
        return;
    }

    MissionStock stock;
    SalvageRecord rows(&database);
    rows.Open(dbOpenDynaset, nullptr, 0);

    for (const EditorObject* object : objects)
    {
        if (object->salvage.empty())
        {
            continue;
        }

        const long structureId = makeCaptureable(database, missionId, *object);
        int32_t item = 0;

        for (const MCNamedCount& part : object->salvage)
        {
            const std::expected<uint8_t, std::string> partId = MCPartNamed(stock.parts(), part.Name);

            // (The text's checks take only a part there is.)
            if (!partId.has_value())
            {
                SayOfSave(partId.error().c_str());
                continue;
            }

            rows.AddNew();
            rows.m_StructureID = structureId;
            rows.m_SalvageItem = ++item;
            rows.m_ItemID = *partId;
            rows.m_Quantity = part.Count;
            rows.Update();
        }
    }
}

void EditorMap::deleteSalvage(DaoDatabase& database, long missionId)
{
    SalvageRecord rows(&database);
    rows.Open(dbOpenDynaset, nullptr, 0);

    if (rows.IsEOF())
    {
        return;
    }

    std::set<long> structureIds;
    StructureRecord structures(&database);
    structures.Open(dbOpenDynaset, nullptr, 0);
    CString filter;
    filter.Format(MISSION_ID_FILTER, missionId);

    for (BOOL found = structures.FindFirst(filter); found; found = structures.FindNext(filter))
    {
        structureIds.insert(structures.m_StructureID);
    }

    for (rows.MoveFirst(); !rows.IsEOF(); rows.MoveNext())
    {
        if (structureIds.contains(static_cast<long>(rows.m_StructureID)))
        {
            rows.Delete();
        }
    }
}

void EditorMap::addStructureLink(DaoDatabase& database, const EditorObject& structure, long controllerId)
{
    StructureLink link(&database);
    link.Open(dbOpenDynaset, nullptr, 0);
    link.AddNew();
    int32_t block = 0;
    int32_t vertex = 0;
    int32_t number = 0;
    structureIndex(structure, &block, &vertex, &number);
    link.m_Block = block;
    link.m_Vertex = vertex;
    link.m_Number = number;
    link.m_StructureID = controllerId;
    link.m_Inactive = FALSE;
    link.Update();
}

bool EditorMap::writeStructures(DaoDatabase& database, long missionId)
{
    try
    {
        // The controllers' rows and their links.
        for (ControlLink* link : controlLinks)
        {
            POINT cell;
            link->getCell(&cell);
            const EditorObject* controller = objectCoveringCell(cell.x, cell.y);

            if (controller == nullptr)
            {
                continue;
            }

            const int32_t controllerClass = objectLibrary->linkClass(controller->id);

            if (controllerClass == 0 || !ControlLink::isControllerClass(controllerClass))
            {
                continue;
            }

            // A plant that stands still is scenery until it feeds something.
            if (controller->isLeftAlone || (link->linked.empty() && objectLibrary->isIdlePlant(controller->id)))
            {
                continue;
            }

            StructureRecord structures(&database);
            structures.Open(dbOpenDynaset, nullptr, 0);
            writeStructureRow(structures, missionId, *controller, controllerClass);
            structures.MoveLast();
            const long controllerId = structures.m_StructureID;
            std::vector<POINT> cells(static_cast<size_t>(link->linkedCount()));
            link->getLinkedCells(cells.data(), static_cast<int32_t>(cells.size()));
            // Once each: a power station may feed a turret by itself and by its control.
            std::set<const EditorObject*> written;
            const auto addOnce = [&](const EditorObject& structure)
            {
                if (written.insert(&structure).second)
                {
                    addStructureLink(database, structure, controllerId);
                }
            };

            for (const POINT& linkedCell : cells)
            {
                const EditorObject* linked = objectCoveringCell(linkedCell.x, linkedCell.y);

                if (linked == nullptr || !ControlLink::controls(controllerClass, objectIdClass(linked->id)))
                {
                    continue;
                }

                addOnce(*linked);

                if (controllerClass != OBJECT_CLASS_POWER_STATION)
                {
                    continue;
                }

                // A power station also controls what the controls it is linked to have: their turrets or sensor towers.
                for (ControlLink* controls : controlLinks)
                {
                    if (!controls->isFor(*linked))
                    {
                        continue;
                    }

                    std::vector<POINT> turretCells(static_cast<size_t>(controls->linkedCount()));
                    controls->getLinkedCells(turretCells.data(), static_cast<int32_t>(turretCells.size()));

                    for (const POINT& turretCell : turretCells)
                    {
                        const EditorObject* fed = objectCoveringCell(turretCell.x, turretCell.y);

                        if (fed != nullptr && ControlLink::controls(objectIdClass(linked->id), objectIdClass(fed->id)))
                        {
                            addOnce(*fed);
                        }
                    }

                    break;
                }
            }
        }

        // The other structures with a role: classes 2-8, and the turrets no control has.
        for (EditorObject* object : objects)
        {
            const int32_t objectClass = objectIdClass(object->id);

            if (!isMissionStructure(objectClass) || object->isLeftAlone)
            {
                continue;
            }

            if (objectClass == OBJECT_CLASS_TURRET &&
                std::ranges::any_of(controlLinks, [&](const ControlLink* link)
                                    { return !link->isPower() && (link->isFor(*object) || link->isLinked(*object)); }))
            {
                continue;
            }

            StructureRecord structures(&database);
            structures.Open(dbOpenDynaset, nullptr, 0);
            writeStructureRow(structures, missionId, *object, objectClass);
        }

        return true;
    }
    catch (DaoException* e)
    {
        reportStructureError(e);
        return false;
    }
}

namespace
{
    /// <summary>What stands between the lines of a message naming several problems.</summary>
    const char* const MESSAGE_LINE_BREAK = "\n";

    /// <summary>Says <paramref name="message"/> in a message box.</summary>
    /// <returns>false.</returns>
    bool refuseMission(const CString& message)
    {
        CString caption;
        caption.LoadString(IDS_MCEDITOR);
        showMessageBox(message, caption, MB_OK);
        return false;
    }

    /// <summary>What the save says of the problem <paramref name="kind"/> that stops it, one of <paramref name="problems"/>.</summary>
    CString refusalOf(MCMapProblemKind kind, const MCMapFacts& map, const std::vector<MCMapProblem>& problems)
    {
        const auto ofTeams = [](UINT text, const std::array<int32_t, 2>& counts)
        {
            CString message;
            message.Format(text, static_cast<long>(counts[0]), static_cast<long>(counts[1]));
            return message;
        };

        CString message;

        switch (kind)
        {
            case MCMapProblemKind::NoObjectives:
                message.LoadString(IDS_THIS_MISSION_NEEDS_AT);
                break;
            case MCMapProblemKind::NoDropZones:
                message.LoadString(IDS_THIS_MAP_REQUIRES_AT);
                break;
            case MCMapProblemKind::NoUnits:
                message.LoadString(IDS_THIS_MISSION_REQUIRES_AT);
                break;
            case MCMapProblemKind::TeamObjectives:
                return ofTeams(IDS_A_MULTIPLAYER_MISSION_REQUIRES, map.Objectives);
            case MCMapProblemKind::TeamDropZones:
                return ofTeams(IDS_YOU_MUST_ASSIGN_THREE, map.DropZones);
            case MCMapProblemKind::TooManyObjects:
                message.LoadString(IDS_THIS_MAP_CONTAINS_TOO);
                break;
            case MCMapProblemKind::TooManyPlayObjects:
                message.LoadString(IDS_THIS_MAP_CONTAINS_TOO_MANY_GAME);
                break;
            default:
            {
                // Port-only (Redux HD): the game's limits on a match map, a line each.
                for (const MCMapProblem& problem : problems)
                {
                    if (problem.Kind == kind)
                    {
                        message += message.IsEmpty() ? "" : MESSAGE_LINE_BREAK;
                        message += problem.Sentence.c_str();
                    }
                }

                break;
            }
        }

        return message;
    }
}

bool EditorMap::checkMission([[maybe_unused]] DaoDatabase& database, const CString& name,
                             std::vector<MoverObject*>& toClear)
{
    // Only what stops a save is asked for here: the units that can't move are said once it's written.
    const MCMapFacts map = mapFactsOf(*this, nullptr);
    const std::vector<MCMapProblem> problems = MCMapProblemsOf(map);

    for (const MCMapProblem& problem : problems)
    {
        if (MCStopsSave(problem.Kind))
        {
            return refuseMission(refusalOf(problem.Kind, map, problems));
        }

        if (problem.Kind != MCMapProblemKind::WallGone)
        {
            continue;
        }

        if (MoverObject* const mover = moverWithoutWall(*problem.Piece, toClear); mover != nullptr)
        {
            if (!askOfGoneWall(*mover))
            {
                return false;
            }

            toClear.push_back(mover);
        }
    }

    // Port-only (Redux HD): what its units carry and its player starts with, which a change since the text was read may
    // have made impossible.
    if (const CString refusal = missionRefusal(*this, name); !refusal.IsEmpty())
    {
        return refuseMission(refusal);
    }

    return true;
}

MoverObject* EditorMap::moverWithoutWall(const MCMapPiece& piece, std::span<MoverObject* const> asked)
{
    for (EditorObject* const moverObject : movers)
    {
        auto* const mover = static_cast<MoverObject*>(moverObject);

        if (isPiece(*mover, piece) && mover->brain != nullptr && mover->brain->goneWall(*this) != nullptr &&
            std::ranges::find(asked, mover) == asked.end())
        {
            return mover;
        }
    }

    return nullptr;
}

bool EditorMap::askOfGoneWall(const MoverObject& mover)
{
    CString format;
    format.LoadString(IDS_ORDERS_WALL_GONE);
    CString question;
    question.Format(format, objectLibrary->moverName(mover.id),
                    targetName(static_cast<uint32_t>(mover.brain->goneWall(*this)->objectId)));
    CString caption;
    caption.LoadString(IDS_MCEDITOR);
    return showMessageBox(question, caption, MB_YESNO) == IDYES;
}

bool SingleMap::saveMission(DaoDatabase& database, CString& name, MissionSave save)
{
    const CString dispatchPath = dispatchPathOf(name);

    if (!missionText.write(dispatchPath, artillerySmall, artilleryLarge, artillerySensor, artilleryCamera))
    {
        ThrowCannotWrite(dispatchPath);
    }

    if (!saveRows(database, name, save))
    {
        return false;
    }

    // The campaign file: Teditor\campaign.txt with the mission's name in it.
    const std::vector<char> campaign = readTemplate(dataPath() + "\\Teditor\\campaign.txt");
    const CString campaignPath = campaignPathOf(name);
    FILE* file = openFile(campaignPath, "w+b");

    if (file == nullptr)
    {
        ThrowCannotWrite(campaignPath);
    }

    std::fprintf(file, campaign.data(), static_cast<LPCTSTR>(name));
    closeWritten(file, campaignPath);
    writeSave(name, nullptr);
    return true;
}

bool SingleMap::saveRows(DaoDatabase& database, const CString& name, MissionSave save)
{
    MissionRecordSet mission(&database);
    mission.Open(dbOpenDynaset, nullptr, 0);
    CString filter;
    filter.Format(MISSION_NAME_FILTER, static_cast<LPCTSTR>(name));

    if (!mission.FindFirst(filter))
    {
        mission.AddNew();
    }
    else
    {
        mission.Edit();
    }

    mission.m_MissionFileName = name;
    mission.m_MissionName = name;
    mission.m_ScriptFileName = name + SCRIPT_FILE_SUFFIX;
    mission.m_BriefingFileName = name + ".txt";
    mission.m_MapSize = sizeStep();
    mission.m_MissionDateTime = COleDateTime::GetCurrentTime();
    mission.m_Multiplayer = FALSE;
    mission.m_TerrainFileName = name;
    mission.m_ArtilleryLarge = artilleryLarge;
    mission.m_ArtillerySensor = artillerySensor;
    mission.m_ArtilleryCamera = artilleryCamera;
    mission.m_TimeLimit = timeLimit;
    mission.m_ArtillerySmall = artillerySmall;
    mission.m_PlayerForceLimit = playerForceLimit;
    mission.m_Planet = tileSetStringOffset == GTILES_OFFSET ? "Garotte" : "PortArthur";
    mission.m_TimeOfDay = static_cast<long>(timeOfDay);
    mission.m_Weather = weather;
    mission.Update();
    mission.FindLast(filter);
    const long missionId = mission.m_MissionID;
    // Port: rows not all written stop the save, which rolls them back (DaoTransaction); the original went on.
    const bool rowsWritten = saveUnits(database, missionId, save) && writeDropZones(database, missionId);
    mission.Close();
    return rowsWritten;
}

std::vector<EditorSaveFile> SingleMap::missionFiles(DaoDatabase& database, const CString& name, MissionSave save)
{
    std::vector<EditorSaveFile> files = EditorMap::missionFiles(database, name, save);
    files.push_back({dispatchPathOf(name), EditorFileWrite::Alone});
    files.push_back({campaignPathOf(name), EditorFileWrite::Shared});
    files.push_back({SAVE_WORK_FILE, EditorFileWrite::Shared});
    files.push_back({RESPONSE_FILE, EditorFileWrite::Alone});
    files.push_back({soloSavePathOf(name) + NEW_FILE_SUFFIX, EditorFileWrite::Alone});
    files.push_back({soloSavePathOf(name), EditorFileWrite::Replaced});
    addOwnFiles(files, startFilesOf(name, "").files);
    return files;
}

std::vector<OwnFile> SingleMap::ownFiles(const CString& name) const
{
    std::vector<OwnFile> files = EditorMap::ownFiles(name);
    std::ranges::move(startFilesOf(name, "").files, std::back_inserter(files));
    return files;
}

SoloStartFiles SingleMap::startFilesOf(const CString& name, std::string_view start) const
{
    return soloStartFilesOf(force, shop, name, start, baseShop());
}

void SingleMap::writeSave(const CString& name, const char* saveName)
{
    const std::vector<char> save = readTemplate(dataPath() + "\\Teditor\\sol.txt");
    const SaveWorkFiles workFiles;
    FILE* file = openFile(SAVE_WORK_FILE, "w+b");

    if (file == nullptr)
    {
        ThrowCannotWrite(SAVE_WORK_FILE);
    }

    // Original behaviour: the game state name is the save name, which the mission save leaves null; the C library
    // prints that as "(null)".
    CString text;
    text.Format(save.data(), saveName != nullptr ? saveName : "(null)",
                static_cast<long>(tileSetStringOffset == GTILES_OFFSET ? 1 : 0), resourcePoints);
    // Port-only (Redux HD): with the mission's own starting force, and its own shop below.
    const SoloStartFiles start = startFilesOf(name, static_cast<LPCTSTR>(text));
    std::fputs(start.start.c_str(), file);
    closeWritten(file, SAVE_WORK_FILE);
    writeOwnFiles(start.files);

    // The packet file's list: the save, then the player's inventory (without an Uller or with it).
    {
        CStdioFile response;

        if (!response.Open(RESPONSE_FILE, CFile::modeCreate | CFile::modeWrite))
        {
            ThrowCannotWrite(RESPONSE_FILE);
        }

        response.WriteString(CString(SAVE_WORK_FILE) + "\n");
        response.WriteString(start.shopPath + "\n");
        response.Close();
    }

    buildPacketFile(RESPONSE_FILE, soloSavePathOf(saveName != nullptr ? CString(saveName) : name));
}
