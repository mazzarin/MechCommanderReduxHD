#include "stdafx.h"
#include "abl/MCAblModule.h"
#include "abl/MCAblRuntime.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCMovePathManager.h"
#include "ai/MCObjectMap.h"
#include "ai/MCScenarioMap.h"
#include "engine/MCByteFlag.h"
#include "engine/MCCraterManager.h"
#include "main/MCGameContext.h"
#include "mission/MCScenario.h"
#include "object/MCBattleMech.h"
#include "object/MCBrainSchedule.h"
#include "object/MCCommander.h"
#include "object/MCContactSystem.h"
#include "object/MCEffectSystem.h"
#include "object/MCFire.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectType.h"
#include "object/MCTeam.h"
#include "object/MCTrain.h"
#include "object/MCTrainManager.h"
#include "save/MCSaveFieldsParts.h"
#include "terrain/MCMapBlockManager.h"
#include "terrain/MCTerrain.h"

// The fields of the mission itself: its objectives and clock, the scripts, the maps, and the lists, pools and queues the
// battle's objects stand in.

namespace
{
    /// <summary>A tile's words, as the save has them: two of 8 hex digits.</summary>
    constexpr size_t TileBytes = sizeof(uint32_t) * 2;

    /// <summary>A number's bytes, the highest first whatever the machine's order.</summary>
    void PutBytes(std::span<uint8_t> bytes, uint32_t value)
    {
        for (size_t i = 0; i < sizeof(value); i++)
        {
            bytes[i] = static_cast<uint8_t>(value >> (8 * (sizeof(value) - 1 - i)));
        }
    }

    uint32_t TakeBytes(std::span<const uint8_t> bytes)
    {
        uint32_t value = 0;

        for (size_t i = 0; i < sizeof(value); i++)
        {
            value = value << 8 | bytes[i];
        }

        return value;
    }

    /// <summary>Rows of bytes, a line each.</summary>
    void Rows(MCSaveArchive& a, std::string_view name, size_t rows, size_t bytes,
              const std::function<void(size_t, std::span<uint8_t>)>& put,
              const std::function<void(size_t, std::span<const uint8_t>)>& take)
    {
        if (a.Noting())
        {
            a.Unsaved(name, MCFieldMark::Saved, {});
            return;
        }

        a.Within(name,
                 [&]
                 {
                     std::vector<uint8_t> row(bytes);

                     for (size_t i = 0; i < rows; i++)
                     {
                         const std::string number = std::to_string(i);

                         if (a.Writing())
                         {
                             put(i, row);
                             a.SetLine(number, MCSaveText::Hex(row));
                         }
                         else if (std::optional<std::string_view> line = a.Line(number))
                         {
                             const std::string_view whole = *line;

                             if (MCSaveText::TakeHex(*line, row))
                             {
                                 take(i, row);
                             }
                             else
                             {
                                 a.Fail(MCSaveFault::Unread, number, whole);
                             }
                         }
                     }
                 });
    }

    /// <summary>What a side has seen: a byte for each of the map's corners.</summary>
    void SeenBy(MCSaveArchive& a, std::string_view name, MCOptionalRef<MCByteFlag> seen)
    {
        const size_t rows = seen.has_value() ? seen->get().Rows() : 0;
        const size_t columns = seen.has_value() ? seen->get().Columns() : 0;
        const auto rowOf = [&](size_t row) { return seen->get().Data().subspan(row * columns, columns); };
        Rows(
            a, name, rows, columns,
            [&](size_t row, std::span<uint8_t> bytes) { std::ranges::copy(rowOf(row), bytes.begin()); },
            [&](size_t row, std::span<const uint8_t> bytes) { seen->get().SetRow(row, bytes); });
    }

    constexpr std::string_view Transient = "a script's run leaves none of it";
    constexpr std::string_view Compiled = "the scripts are compiled by the mission's own load";
    constexpr std::string_view Scratch = "each search for a path starts it anew";
    constexpr std::string_view FromFile = "the mission's own load reads it";
    constexpr std::string_view FromObjects = "filled as the objects are put back";
    constexpr std::string_view MadeByLoad = "the mission's own load makes it";
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCScenarioObjective& o) -> void
{
    a.Class("MCScenarioObjective");
    MC_REBUILT(Name, FromFile);
    // A script may change both in the battle (SetObjectiveType, SetObjectivePos).
    MC_SAVED(Type);
    MC_SAVED(Position);
    MC_REBUILT(Radius, FromFile);
    MC_REBUILT(Points, FromFile);
    MC_SAVED(Status);
    MC_SAVED(TimeLeft);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCObjectiveList& o) -> void
{
    a.Class("MCObjectiveList");
    MC_SAVED(_Slots);
    MC_REBUILT(_Count, FromFile);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPart& o) -> void
{
    a.Class("MCPart");
    MC_SAVED(Object);
    MC_SAVED(Created);
    MC_REBUILT(ObjNumber, FromFile);
    MC_SAVED(PaintScheme);
    MC_SAVED(Active);
    MC_SAVED(Exists);
    MC_SAVED(Destroyed);
    MC_SAVED(Position);
    MC_SAVED(Velocity);
    MC_SAVED(Rotation);
    MC_SAVED(GestureId);
    MC_SAVED(Alignment);
    MC_SAVED(TeamId);
    MC_SAVED(CommanderId);
    MC_REBUILT(MyIcon, FromFile);
    MC_REBUILT(ControlType, FromFile);
    MC_REBUILT(ControlDataType, FromFile);
    MC_REBUILT(ProfileName, FromFile);
    MC_REBUILT(Pilot, FromFile);
    MC_SAVED(Captureable);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCCreatedPart& o) -> void
{
    a.Class("MCCreatedPart");
    MC_SAVED(PartId);
    MC_SAVED(Created);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCScenario& o) -> void
{
    a.Class("MCScenario");

    // As many as the mission's file has: a later release's may have more or fewer.
    if (a.Noting())
    {
        MC_SAVED_BELOW(Parts);
    }
    else
    {
        a.Within("Parts",
                 [&]
                 {
                     for (size_t i = 0; i < o.Parts.size(); i++)
                     {
                         a.Value(std::to_string(i), o.Parts[i]);
                     }
                 });
    }

    MC_SAVED(Objectives);
    MC_SAVED(CreatedParts);
    MC_SAVED_APART(ScenarioObjectList, "with the lists");
    MC_REBUILT(ScenarioScript, FromFile);
    MC_REBUILT(ScenarioScriptHandle, Compiled);
    MC_SAVED(TimeLimit);
    MC_SAVED(StartUpCountdown);
    MC_SAVED(StartUpTurns);
    MC_SAVED_APART(ScenarioBrain, "with the scripts");
    MC_REBUILT(ScenarioBrainParams, MadeByLoad);
    MC_REBUILT(ScenarioBrainHandleMessage, Compiled);
    MC_REBUILT(OldPalette, MadeByLoad);
    MC_REBUILT(MarineProfile, FromFile);
    MC_REBUILT(CaptureChance, FromFile);
    MC_SAVED(ScenarioTuneNum);
    MC_SAVED(AlwaysRevealed);
    MC_REBUILT(GodMode, FromFile);
    MC_REBUILT(MaxVisualRange, FromFile);
    MC_REBUILT(FireVisualRange, FromFile);
    MC_REBUILT(MaxWeaponRange, FromFile);
    MC_REBUILT(BaseSensorRange, FromFile);
    MC_REBUILT(CycleLength, FromFile);
    MC_SAVED(DroppedTons);
    MC_REBUILT(BonusTonnageDivisor, FromFile);
    MC_REBUILT(BonusPointsPerTon, FromFile);
    MC_REBUILT(HasOutputBlock, FromFile);
    MC_SAVED(TwoMinuteWarningPlayed);
    MC_SAVED(ThirtySecondWarningPlayed);
    MC_SAVED(StartingUp);
    MC_SAVED_APART(MusicPending, "with the music");
    MC_REBUILT(_Loaded, MadeByLoad);
    MC_NOT_NEEDED(MissionStartTime, "the wall clock's, read by a match alone");
    MC_NOT_NEEDED(RunningTime, "the wall clock's, read by a match alone");
    MC_SAVED_APART(_Warriors, "a section each");
    MC_REBUILT(_SensorContactShapes, MadeByLoad);
    MC_REBUILT(_WaypointMarkers, MadeByLoad);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCScenarioMap& o) -> void
{
    a.Class("MCScenarioMap");
    const size_t width = a.Noting() ? 0 : static_cast<size_t>(o.Width);
    const size_t height = a.Noting() ? 0 : static_cast<size_t>(o.Height);
    // Each tile's two words whole, the cells units have reserved with the rest: they are not their holders' alone to
    // give. Two units may hold one cell, and the first to let go frees it for both.
    Rows(
        a, "Map", height, width * TileBytes,
        [&](size_t row, std::span<uint8_t> bytes)
        {
            for (size_t col = 0; col < width; col++)
            {
                const MCMapTile& tile = o.Map[row * width + col];
                PutBytes(bytes.subspan(col * TileBytes, sizeof(uint32_t)), tile.Cells);
                PutBytes(bytes.subspan(col * TileBytes + sizeof(uint32_t), sizeof(uint32_t)), tile.Overlay);
            }
        },
        [&](size_t row, std::span<const uint8_t> bytes)
        {
            for (size_t col = 0; col < width; col++)
            {
                MCMapTile& tile = o.Map[row * width + col];
                tile.Cells = TakeBytes(bytes.subspan(col * TileBytes, sizeof(uint32_t)));
                tile.Overlay = TakeBytes(bytes.subspan(col * TileBytes + sizeof(uint32_t), sizeof(uint32_t)));
                a.Expect("Overlay", tile.OverlayType() < static_cast<uint32_t>(NumOverlayTypes));
            }
        });
    MC_REBUILT(Height, FromFile);
    MC_REBUILT(Width, FromFile);
    MC_REBUILT(BaseElevation, FromFile);
    MC_SAVED(PreservedTiles);
    MC_SAVED(PreserveMapTiles);
    MC_NOT_NEEDED(PathMap, "only a marked path counts on it, and nothing marks one");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPreservedTile& o) -> void
{
    a.Class("MCPreservedTile");
    MC_SAVED(Row);
    MC_SAVED(Col);
    MC_SAVED(Cells);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGlobalMap& o) -> void
{
    a.Class("MCGlobalMap");
    MC_REBUILT(Height, FromFile);
    MC_REBUILT(Width, FromFile);
    MC_REBUILT(SectorDim, FromFile);
    MC_REBUILT(SectorHeight, FromFile);
    MC_REBUILT(SectorWidth, FromFile);
    MC_REBUILT(NumAreas, FromFile);
    MC_REBUILT(NumDoors, FromFile);
    MC_REBUILT(NumDoorInfos, FromFile);
    MC_REBUILT(NumDoorLinks, FromFile);
    MC_NOT_NEEDED(NoWay, "a second's alone: the next search finds it again");
    MC_NOT_NEEDED(NoWayRound, "a second's alone: the next search finds it again");
    MC_NOT_NEEDED(OpenedGroups, "worked out from the map and its areas when next asked for");
    MC_SAVED(GoalSectorR);
    MC_SAVED(GoalSectorC);
    MC_NOT_NEEDED(_MinTileR, "the map's making alone uses it");
    MC_NOT_NEEDED(_MaxTileR, "the map's making alone uses it");
    MC_NOT_NEEDED(_MinTileC, "the map's making alone uses it");
    MC_NOT_NEEDED(_MaxTileC, "the map's making alone uses it");
    MC_REBUILT(SmallAreaMap, FromFile);
    MC_SAVED_BELOW(PathCostTable);
    MC_REBUILT(PathCostsInFile, FromFile);
    MC_REBUILT(AreaMap, FromFile);
    MC_SAVED_AS_LONG(Areas);
    MC_SAVED_AS_LONG(Doors);
    MC_REBUILT(DoorInfos, FromFile);
    MC_REBUILT(DoorLinks, FromFile);
    MC_NOT_NEEDED(_OpenList, Scratch);
    MC_REBUILT(_Rule, FromFile);

    if (a.Noting())
    {
        return;
    }

    if (a.Reading())
    {
        o.GroundChanged();
    }

    // The routes' costs that aren't the file's any more, each by its place: found again since, or closed.
    std::vector<std::pair<uint32_t, uint8_t>> changed;

    for (size_t i = 0; a.Writing() && i < std::min(o.PathCostTable.size(), o.PathCostsInFile.size()); i++)
    {
        if (o.PathCostTable[i] != o.PathCostsInFile[i])
        {
            changed.emplace_back(static_cast<uint32_t>(i), o.PathCostTable[i]);
        }
    }

    size_t count = changed.size();
    a.Count("PathCostTable", count, o.PathCostTable.size());
    changed.resize(count);
    a.Within("PathCostTable",
             [&]
             {
                 for (size_t i = 0; i < count && !a.Error(); i++)
                 {
                     const std::string number = std::to_string(i);
                     std::array<uint32_t, 2> cost{changed[i].first, changed[i].second};
                     a.Value(number, cost);
                     a.Expect(number, cost[0] < o.PathCostTable.size() && std::in_range<uint8_t>(cost[1]));

                     if (a.Reading() && !a.Error())
                     {
                         o.PathCostTable[cost[0]] = static_cast<uint8_t>(cost[1]);
                     }
                 }
             });
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGlobalMapArea& o) -> void
{
    a.Class("MCGlobalMapArea");
    MC_REBUILT(SectorR, FromFile);
    MC_REBUILT(SectorC, FromFile);
    MC_REBUILT(Type, FromFile);
    MC_REBUILT(FirstDoorInfo, FromFile);
    MC_REBUILT(NumDoors, FromFile);
    MC_SAVED(Open);
    MC_SAVED(Closed);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCGlobalMapDoor& o) -> void
{
    a.Class("MCGlobalMapDoor");
    MC_REBUILT(Row, FromFile);
    MC_REBUILT(Col, FromFile);
    MC_REBUILT(CellR, FromFile);
    MC_REBUILT(CellC, FromFile);
    MC_REBUILT(Length, FromFile);
    MC_SAVED(Open);
    MC_NOT_NEEDED(Cost, Scratch);
    MC_NOT_NEEDED(Parent, Scratch);
    MC_NOT_NEEDED(FromAreaIndex, Scratch);
    MC_NOT_NEEDED(G, Scratch);
    MC_NOT_NEEDED(HPrime, Scratch);
    MC_NOT_NEEDED(FPrime, Scratch);
    MC_REBUILT(Area, FromFile);
    MC_REBUILT(AreaCost, FromFile);
    MC_REBUILT(Direction, FromFile);
    MC_REBUILT(NumLinks, FromFile);
    MC_REBUILT(FirstLink, FromFile);
    MC_NOT_NEEDED(Flags, Scratch);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCAblMissionScriptMessage& o) -> void
{
    a.Class("MCAblMissionScriptMessage");
    MC_SAVED(Line);
    MC_SAVED(Code);
    MC_SAVED(Param);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCAblRuntime& o) -> void
{
    a.Class("MCAblRuntime");
    MC_NOT_NEEDED(Brain, "set anew before each brain's run");
    MC_SAVED(MissionScriptMessages);
    MC_SAVED(MissionMessageCode);
    MC_SAVED(MissionMessageParam);
    MC_REBUILT(_Symbols, Compiled);
    MC_REBUILT(_Registry, Compiled);
    MC_REBUILT(_Instances, Compiled);
    MC_REBUILT(_InstanceCount, Compiled);
    MC_REBUILT(_Libraries, Compiled);
    MC_NOT_NEEDED(_Debugger, "the script debugger's");
    MC_NOT_NEEDED(_DebugInfo, "the script debugger's");
    MC_NOT_NEEDED(_ProfileLog, "the script debugger's");
    MC_NOT_NEEDED(_ProfileLogLines, "the script debugger's");
    MC_SAVED_APART(_Stack, "its eternals, by name (MCSaveScripts)");
    MC_REBUILT(_EternalCount, Compiled);
    MC_SAVED_APART(_Blocks, "by the arrays' names (MCSaveScripts)");
    MC_REBUILT(_FreeBlocks, Compiled);
    MC_REBUILT(_ArrayBlockCount, Compiled);
    MC_NOT_NEEDED(_Segment, Transient);
    MC_NOT_NEEDED(_Code, Transient);
    MC_NOT_NEEDED(_SegmentId, Transient);
    MC_NOT_NEEDED(_CodePosition, Transient);
    MC_NOT_NEEDED(_Token, Transient);
    MC_NOT_NEEDED(_StatementStart, Transient);
    MC_NOT_NEEDED(_Tos, Transient);
    MC_NOT_NEEDED(_Frame, Transient);
    MC_NOT_NEEDED(_StaticData, Transient);
    MC_NOT_NEEDED(_ReturnValue, Transient);
    MC_NOT_NEEDED(_StatementCount, Transient);
    MC_NOT_NEEDED(_LineNumber, Transient);
    MC_NOT_NEEDED(_FileNumber, Transient);
    MC_NOT_NEEDED(_Level, Transient);
    MC_NOT_NEEDED(_ExitWithReturn, Transient);
    MC_NOT_NEEDED(_Routine, Transient);
    MC_NOT_NEEDED(_Module, Transient);
    MC_NOT_NEEDED(_ModuleHandle, Transient);
    MC_NOT_NEEDED(_CallDepth, Transient);
    MC_NOT_NEEDED(_CallModuleInit, Transient);
    MC_NOT_NEEDED(_ExecutionCount, "counts runs for the debugger");
    MC_SAVED(_MaxLoopIterations);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCAblModule& o) -> void
{
    constexpr std::string_view Debugger = "the script debugger's";
    a.Class("MCAblModule");
    MC_NOT_NEEDED(Trace, Debugger);
    MC_NOT_NEEDED(Step, Debugger);
    MC_NOT_NEEDED(TraceEntry, Debugger);
    MC_NOT_NEEDED(TraceExit, Debugger);
    MC_REBUILT(_Runtime, Compiled);
    MC_REBUILT(_Id, Compiled);
    MC_REBUILT(_Name, Compiled);
    MC_REBUILT(_Handle, Compiled);
    MC_REBUILT(_Library, Compiled);
    MC_REBUILT(_StaticData, Compiled);
    MC_SAVED_APART(_Blocks, "by the variables' names (MCSaveScripts)");
    MC_SAVED(_ReturnValue);
    MC_SAVED(_InitCalled);
    MC_NOT_NEEDED(_Watches, Debugger);
    MC_NOT_NEEDED(_BreakPoints, Debugger);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTerrain& o) -> void
{
    constexpr std::string_view Drawing = "the drawing's own";
    a.Class("MCTerrain");
    MC_REBUILT(Name, FromFile);
    MC_REBUILT(Windows, MadeByLoad);
    MC_REBUILT(Tiles, FromFile);
    MC_REBUILT(MapBlocks, "the map's file, then what is broken on it (MCMiscTerrainObject) and the first turn's raise");

    if (a.Reading() && Turn > 0)
    {
        o.MapBlocks->RaiseOffMapBlock();
    }

    MC_REBUILT(PreloadedSlots, MadeByLoad);
    MC_REBUILT(ObjectBlocks, FromFile);

    if (a.Noting())
    {
        MC_SAVED_BELOW(ISVisibleBits);
        MC_SAVED_BELOW(ClanVisibleBits);
        MC_SAVED_BELOW(RenegadesVisibleBits);
    }
    else
    {
        SeenBy(a, "ISVisibleBits", MCOptionalOf(o.ISVisibleBits.get()));
        SeenBy(a, "ClanVisibleBits", MCOptionalOf(o.ClanVisibleBits.get()));
        SeenBy(a, "RenegadesVisibleBits", MCOptionalOf(o.RenegadesVisibleBits.get()));
    }

    MC_REBUILT(TacticalMap, MadeByLoad);
    MC_NOT_NEEDED(ScreenPosX, Drawing);
    MC_NOT_NEEDED(ScreenPosY, Drawing);
    MC_REBUILT(BlockOffsets, MadeByLoad);
    MC_NOT_NEEDED(_UsedBlocks, Drawing);
    MC_NOT_NEEDED(_EdgeBlocks, Drawing);
    MC_NOT_NEEDED(_BlockGround, Drawing);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCEffectSystem& o) -> void
{
    a.Class("MCEffectSystem");
    MC_SAVED(_FireRing);
    MC_SAVED(_CurrentFire);
    MC_REBUILT(_MaxFireBurnTime, FromFile);
    MC_NOT_NEEDED(_SmokeSpheresOut, "counted by the smoke there is");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCCraterData& o) -> void
{
    a.Class("MCCraterData");
    MC_SAVED(CraterShapeId);
    MC_SAVED(Position);
    MC_SAVED(Rotation);
    MC_SAVED(MadeAt);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCCraterManager& o) -> void
{
    a.Class("MCCraterManager");
    // The load made the ring as long as this game's HDFootprints has it, which needn't be what it was as saved.
    const size_t slots = o._Craters.size();
    MC_SAVED(_Craters);
    // A free slot's -1, or one of the marks' shapes.
    const auto drawn = [&o](const MCCraterData& mark)
    { return mark.CraterShapeId >= -1 && mark.CraterShapeId < static_cast<int32_t>(o._Shapes.size()); };
    MC_EXPECT("CraterShapeId", std::ranges::all_of(o._Craters, drawn));
    MC_SAVED_WITHIN(_NextSlot, 0, MCSaveLimits::LastOf(o._Craters));

    if (a.Reading() && !a.Error())
    {
        o.KeepNewest(slots);
    }

    MC_REBUILT(_Shapes, FromFile);
    MC_REBUILT(_ShapeCount, FromFile);
    MC_REBUILT(_FileName, FromFile);
    MC_REBUILT(_HdArtOwner, MadeByLoad);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCSensorSystemManager& o) -> void
{
    a.Class("MCSensorSystemManager");

    if (a.Noting())
    {
        MC_SAVED_BELOW(_Sensors);
    }
    else
    {
        // All there, each with its number, before the first is read: an object's is found by it.
        size_t count = o._Sensors.size();
        a.Count("_Sensors", count);

        while (o._Sensors.size() < count && !a.Error())
        {
            o.MakeSensor();
        }
    }

    MC_SAVED(_Free);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCPotentialContactManager& o) -> void
{
    a.Class("MCPotentialContactManager");

    if (a.Noting())
    {
        MC_SAVED_BELOW(_Pool);
        MC_SAVED_BELOW(_Lists);
    }
    else
    {
        size_t count = o._Pool.size();
        // Its numbers are 16-bit.
        a.Count("_Pool", count, size_t{std::numeric_limits<uint16_t>::max()} + 1);

        while (o._Pool.size() < count)
        {
            o._Pool.push_back(std::make_shared<MCPotentialContact>());
            o._Pool.back()->Id = static_cast<uint16_t>(o._Pool.size() - 1);
        }

        a.Within("_Lists",
                 [&]
                 {
                     for (size_t i = 0; i < o._Lists.size(); i++)
                     {
                         std::vector<uint16_t> ids(o._Lists[i].begin(), o._Lists[i].end());
                         a.Value(std::to_string(i), ids);

                         if (a.Reading())
                         {
                             o._Lists[i].clear();

                             for (const uint16_t id : ids)
                             {
                                 if (id < o._Pool.size())
                                 {
                                     o._Pool[id]->ListEntry = o._Lists[i].insert(o._Lists[i].end(), id);
                                 }
                             }
                         }
                     }
                 });
    }

    MC_SAVED(_Free);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCTrainManager& o) -> void
{
    a.Class("MCTrainManager");

    if (a.Noting())
    {
        MC_SAVED_BELOW(_Trains);
    }
    else
    {
        size_t count = o._Trains.size();
        a.Count("_Trains", count);

        // A train with no cars left is taken out: the saved ones stand in their places.
        o._Trains.resize(count);

        for (std::shared_ptr<MCTrain>& train : o._Trains)
        {
            if (train == nullptr)
            {
                train = std::make_shared<MCTrain>();
            }
        }
    }

    MC_NOT_NEEDED(_Removed, "kept only until the turn is over");
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCObjectPosition& o) -> void
{
    a.Class("MCObjectPosition");
    MC_SAVED_APART(Object, "its key is the record's");
    MC_SAVED(TileR);
    MC_SAVED(TileC);
    MC_SAVED(CellR);
    MC_SAVED(CellC);
    MC_SAVED(MapCellR);
    MC_SAVED(MapCellC);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCObjectMap& o) -> void
{
    a.Class("MCObjectMap");
    MC_REBUILT(_Height, FromFile);
    MC_REBUILT(_Width, FromFile);

    if (a.Noting())
    {
        MC_SAVED_BELOW(_Positions);
        MC_REBUILT(_Rows, "each record goes back on its row, in its order there");
        return;
    }

    // Every record, the rows' in their order, then those on no row (off the map).
    std::vector<std::shared_ptr<MCObjectPosition>> records;

    if (a.Writing())
    {
        std::unordered_set<const MCObjectPosition*> onRows;

        for (const std::vector<std::shared_ptr<MCObjectPosition>>& row : o._Rows)
        {
            for (const std::shared_ptr<MCObjectPosition>& record : row)
            {
                records.push_back(record);
                onRows.insert(record.get());
            }
        }

        for (const std::shared_ptr<MCObjectPosition>& record : o._Positions)
        {
            if (!onRows.contains(record.get()))
            {
                records.push_back(record);
            }
        }

        std::erase_if(records, [&a](const std::shared_ptr<MCObjectPosition>& record)
                      { return a.Keys().Of(record->Object.lock()) == MCSaveKeys::None; });
    }

    size_t count = records.size();
    a.Count("_Positions", count);

    if (a.Reading())
    {
        o._Positions.clear();
        std::ranges::for_each(o._Rows, [](auto& row) { row.clear(); });
    }

    // A unit is always on the map. Anything else can be off it (a train before it comes on).
    const auto placed = [](const MCObjectPosition& record, const MCGameObject& object)
    {
        return GameMap().OnMap(record.TileR, record.TileC)
                   ? record.CellR >= 0 && record.CellR < MapCellDim && record.CellC >= 0 && record.CellC < MapCellDim
                   : !IsMoverClass(object.ObjectClass);
    };

    a.Within("_Positions",
             [&]
             {
                 for (size_t i = 0; i < count && !a.Error(); i++)
                 {
                     const std::string number = std::to_string(i);

                     if (a.Writing())
                     {
                         std::weak_ptr<MCGameObject> object = records[i]->Object;
                         a.Value(number, object);
                         a.Value(number, *records[i]);
                         const std::shared_ptr<MCGameObject> placedThing = object.lock();
                         a.Expect(number, placedThing == nullptr || placed(*records[i], *placedThing));
                         continue;
                     }

                     auto record = std::make_shared<MCObjectPosition>();
                     a.Value(number, record->Object);
                     a.Value(number, *record);

                     // An object the mission no longer has (a later release's) leaves its record with it.
                     if (const std::shared_ptr<MCGameObject> object = record->Object.lock())
                     {
                         a.Expect(number, placed(*record, *object));
                         o._Positions.insert(record);
                         object->SetObjPosition(record);
                         o.Link(std::move(record));
                     }
                 }
             });
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCObjectQueue& o) -> void
{
    a.Class("MCObjectQueue");
    MC_SAVED_APART(_Lists, "with the lists");
    MC_SAVED_APART(_TurnEnders, "with the lists");
    MC_REBUILT(_ListsByName, FromObjects);
    MC_REBUILT(_BlockLists, FromObjects);
    MC_REBUILT(_RecentParts, FromObjects);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCObjectList& o) -> void
{
    a.Class("MCObjectList");
    MC_REBUILT(BlockNumber, MadeByLoad);
    MC_SAVED_APART(_Name, "with the lists");
    MC_SAVED_APART(_Objects, "with the lists");
    MC_REBUILT(_Count, FromObjects);
    MC_REBUILT(_Parts, FromObjects);
    MC_REBUILT(_PartsKept, FromObjects);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCObjectSystem& o) -> void
{
    a.Class("MCObjectSystem");
    MC_REBUILT(Types, MadeByLoad);
    MC_SAVED_APART(Lists, "with the lists");
    MC_REBUILT(ClanMechs, MadeByLoad);
    MC_REBUILT(InnerSphereMechs, MadeByLoad);
    MC_REBUILT(RenegadesMechs, MadeByLoad);
    MC_REBUILT(Icons, MadeByLoad);
    MC_REBUILT(Weapons, MadeByLoad);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCMovePathManager& o) -> void
{
    a.Class("MCMovePathManager");

    if (a.Noting())
    {
        MC_SAVED_BELOW(_Queue);
        MC_NOT_NEEDED(_WholeMapSearched, "an update's alone: each starts with it unset");
        return;
    }

    size_t count = o._Queue.size();
    a.Count("_Queue", count);

    if (a.Reading())
    {
        o._Queue.clear();

        for (size_t i = 0; i < count && !a.Error(); i++)
        {
            o._Queue.push_back(std::make_shared<MCPathQueueRec>());
            a.Within("_Queue",
                     [&]
                     {
                         a.Value(std::to_string(i), *o._Queue.back());
                         a.Expect("Pilot", !o._Queue.back()->Pilot.expired());
                     });
        }

        return;
    }

    size_t index = 0;

    for (const std::shared_ptr<MCPathQueueRec>& request : o._Queue)
    {
        a.Within("_Queue",
                 [&]
                 {
                     a.Value(std::to_string(index++), *request);
                     a.Expect("Pilot", !request->Pilot.expired());
                 });
    }
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCBrainSchedule& o) -> void
{
    a.Class("MCBrainSchedule");
    MC_SAVED(_Spread);
    MC_SAVED(_Frame);
    MC_SAVED(_Ran);
    MC_SAVED(_Budget);
    MC_SAVED(_Waiting);
    MC_SAVED(_LateDue);
    MC_SAVED(_NextDue);
}

auto MCSaveFields::Fields(MCSaveArchive& a, MCForces& o) -> void
{
    a.Class("MCForces");
    MC_SAVED_APART(Teams, "a section each");
    MC_REBUILT(ThirdSide, MadeByLoad);
    MC_SAVED_APART(Commanders, "a section each");
    MC_REBUILT(PlayerTeam, MadeByLoad);
    MC_REBUILT(PlayerCommander, MadeByLoad);
}

auto MCSaveFields::Sensor(int32_t id) -> std::shared_ptr<MCSensorSystem>
{
    const auto& sensors = SensorSystemManager()._Sensors;
    return id >= 0 && std::cmp_less(id, sensors.size()) ? sensors[static_cast<size_t>(id)] : nullptr;
}

auto MCSaveFields::Contact(int32_t id) -> std::shared_ptr<MCPotentialContact>
{
    const auto& contacts = PotentialContactManager()._Pool;
    return id >= 0 && std::cmp_less(id, contacts.size()) ? contacts[static_cast<size_t>(id)] : nullptr;
}

auto MCSaveFields::Trains() -> const std::vector<std::shared_ptr<MCTrain>>&
{
    return TrainManager()._Trains;
}

auto MCSaveFields::HeldFire(const MCFireLink& link) -> std::shared_ptr<MCFire>
{
    return link._Owned;
}

auto MCSaveFields::Reservations(MCSaveArchive& a) -> void
{
    MCMover::MCFiledRangeLocks filed = MCMover::FiledRangeLocks();
    a.Value("ByRoster", filed.ByRoster);
    a.Value("Whole", filed.Whole);
    std::vector<std::pair<uint64_t, std::vector<int32_t>>> holders(filed.Holders.begin(), filed.Holders.end());
    size_t cells = holders.size();
    a.Count("Cells", cells);
    holders.resize(cells);
    a.Within("Cells",
             [&]
             {
                 for (size_t i = 0; i < cells; i++)
                 {
                     const std::string number = std::to_string(i);
                     a.Value(number, holders[i].first);
                     a.Within(number, [&] { a.Value("By", holders[i].second); });
                 }
             });
    std::vector<MCBattleMech::MCStopClaim> claims = MCBattleMech::AllStopClaims();
    size_t count = claims.size();
    a.Count("StopClaims", count);

    if (a.Reading())
    {
        claims.assign(count, {});
    }

    a.Within("StopClaims",
             [&]
             {
                 for (size_t i = 0; i < claims.size(); i++)
                 {
                     const std::string number = std::to_string(i);
                     a.Value(number, claims[i].Cell);
                     a.Value(number, claims[i].PartId);
                 }
             });

    if (a.Reading())
    {
        MCBattleMech::SetStopClaims(claims);
        filed.Holders = {holders.begin(), holders.end()};
        MCMover::SetFiledRangeLocks(filed);
    }
}

auto MCSaveFields::Numbers(MCSaveArchive& a) -> void
{
    // Two units may have had one number (the marines' count down from the top): whose it is now.
    a.Within("MoverRoster",
             [&]
             {
                 for (size_t i = 0; i < MoverRoster.size(); i++)
                 {
                     const std::string number = std::to_string(i);

                     if (a.Reading())
                     {
                         MoverRoster[i].reset();
                     }

                     if (!a.Writing() || a.Keys().Of(MoverRoster[i].lock()) != MCSaveKeys::None)
                     {
                         a.Value(number, MoverRoster[i]);
                     }
                 }
             });

    MCObjectQueue& queue = *ObjectList();
    std::vector<std::weak_ptr<MCBaseObject>> enders;

    for (const auto& [number, object] : queue._TurnEnders)
    {
        enders.push_back(object);
    }

    a.Value("TurnEnders", enders);

    if (a.Reading())
    {
        queue._TurnEnders.clear();

        for (const std::weak_ptr<MCBaseObject>& held : enders)
        {
            if (const std::shared_ptr<MCBaseObject> object = held.lock())
            {
                queue.EndTurnOf(*object);
            }
        }
    }

    a.Value("NextIdNumber", NextIdNumber);
    uint32_t dice = MCPort::RandState();
    a.Value("Dice", dice);

    if (a.Reading())
    {
        MCPort::SeedRand(dice);
    }
}
