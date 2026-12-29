#include "stdafx.h"
#include "save/MCBattleSave.h"
#include "abl/MCAblRuntime.h"
#include "ai/MCMovePathManager.h"
#include "ai/MCMoveSystem.h"
#include "engine/MCCraterManager.h"
#include "main/MCGameContext.h"
#include "main/MCMissionGlobals.h"
#include "logistics/MCDeploy.h"
#include "mission/MCEarthquake.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "object/MCBattleMech.h"
#include "object/MCBrainSchedule.h"
#include "object/MCBuilding.h"
#include "object/MCBuildingMarines.h"
#include "object/MCCameraDrone.h"
#include "object/MCCommander.h"
#include "object/MCContactSystem.h"
#include "object/MCEffectSystem.h"
#include "object/MCFire.h"
#include "object/MCForces.h"
#include "object/MCGate.h"
#include "object/MCMechWarrior.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMoverGroup.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectType.h"
#include "object/MCTeam.h"
#include "object/MCTerrainObject.h"
#include "object/MCTrain.h"
#include "object/MCTrainManager.h"
#include "object/MCTree.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTurret.h"
#include "save/MCSaveArchive.h"
#include "save/MCSaveFieldsParts.h"
#include "sound/MCSoundSystem.h"
#include "terrain/MCTerrain.h"

namespace
{
    /// <summary>The two queues of lists: the battle's, and what the script has yet to bring in.</summary>
    constexpr std::string_view BattleLists = "lists";
    constexpr std::string_view WaitingLists = "waiting";
    /// <summary>The objects on no list, held by another: a fire lit and not burning yet.</summary>
    constexpr std::string_view Held = "held";

    /// <summary>The fire an object of the map has, if it is one that can.</summary>
    MCOptionalRef<MCFireLink> FireOf(MCBaseObject& object)
    {
        switch (object.ObjectClass)
        {
            case MCObjectClass::Building:
                return static_cast<MCBuilding&>(object).FireObject;
            case MCObjectClass::TreeBuilding:
                return static_cast<MCTreeBuilding&>(object).FireObject;
            case MCObjectClass::Tree:
                return static_cast<MCTree&>(object).FireObject;
            case MCObjectClass::MiscTerrainObject:
                return static_cast<MCMiscTerrainObject&>(object).FireObject;
            case MCObjectClass::TerrainObject:
                return static_cast<MCTerrainObject&>(object).FireObject;
            case MCObjectClass::Gate:
                return static_cast<MCGate&>(object).FireObject;
            case MCObjectClass::Turret:
                return static_cast<MCTurret&>(object).FireObject;
            default:
                return std::nullopt;
        }
    }

    /// <summary>An object of the battle, its type's number and its part's, and its key in the save.</summary>
    struct MCSavedObject
    {
        std::string Key;
        int32_t Type = 0;
        int32_t Part = 0;
        std::shared_ptr<MCBaseObject> Object;
    };

    int32_t TypeOf(MCBaseObject& object)
    {
        const std::shared_ptr<MCObjectType> type = object.GetObjectType();
        return type != nullptr ? type->ObjTypeNum : -1;
    }

    /// <summary>The map's parts and the mission's have numbers; what is made in the battle has none (0 or -1).</summary>
    bool HasPart(int32_t part)
    {
        return part > 0;
    }

    /// <summary>
    /// The place among the mission's parts of a unit it has without a part number, one in no commander's groups; 0 for
    /// all else. (Its load keeps the place in IdNumber, and a unit made in the battle is numbered far past them.)
    /// </summary>
    int32_t PlaceOf(const MCBaseObject& object)
    {
        return !HasPart(object.PartId) && IsMoverClass(object.ObjectClass) &&
                       std::cmp_less_equal(object.IdNumber, Scenario()->Parts.size())
                   ? static_cast<int32_t>(object.IdNumber)
                   : 0;
    }

    /// <summary>Every object of the battle in its lists' order, each with its key.</summary>
    class MCBattleObjects
    {
    public:
        /// <summary>The battle as it stands.</summary>
        MCBattleObjects()
        {
            Gather(*ObjectList(), BattleLists);
            Gather(*Scenario()->ScenarioObjectList, WaitingLists);

            for (size_t i = 0; i < _Objects.size(); i++)
            {
                if (const MCOptionalRef<MCFireLink> fire = FireOf(*_Objects[i].Object); fire.has_value())
                {
                    if (std::shared_ptr<MCFire> held = MCSaveFields::HeldFire(*fire))
                    {
                        AddTo(Held, std::move(held));
                    }
                }
            }
        }

        const std::vector<MCSavedObject>& All() const { return _Objects; }
        const MCSaveKeys& Keys() const { return _Keys; }

        /// <summary>The keys on each list, by the queue's name and the list's.</summary>
        const std::vector<std::pair<std::string, std::string>>& Lists() const { return _Lists; }

    private:
        void Gather(const MCObjectQueue& queue, std::string_view name)
        {
            for (const std::shared_ptr<MCObjectList>& list : queue.Lists())
            {
                const std::string named = std::format("{}.{}", name, list->Name());
                // Every list, an empty one too: the mission's load may have put something on it.
                _Lists.emplace_back(named, std::string{});

                for (std::shared_ptr<MCBaseObject> object : *list)
                {
                    if (MCSaveFields::KindOf(object->ObjectClass) != MCObjectKeeping::StartsAgain)
                    {
                        AddTo(named, std::move(object));
                    }
                }
            }
        }

        void AddTo(std::string_view list, std::shared_ptr<MCBaseObject> object)
        {
            const int32_t part = object->PartId;
            std::string key;

            if (HasPart(part))
            {
                const int32_t count = ++_Parts[part];
                key = count == 1 ? std::format("part:{:x}", part) : std::format("part:{:x}:{}", part, count);
            }
            else
            {
                key = std::format("made:{}", ++_Made);
            }

            _Keys.Add(object, key);

            if (_Lists.empty() || _Lists.back().first != list)
            {
                _Lists.emplace_back(std::string(list), std::string{});
            }

            MCSaveText::PutWord(_Lists.back().second, key);
            const int32_t type = TypeOf(*object);
            _Objects.push_back({.Key = std::move(key), .Type = type, .Part = part, .Object = std::move(object)});
        }

        std::vector<MCSavedObject> _Objects;
        MCSaveKeys _Keys;
        std::vector<std::pair<std::string, std::string>> _Lists;
        std::unordered_map<int32_t, int32_t> _Parts;
        int32_t _Made = 0;
    };

    /// <summary>The fields of an object as the class it is.</summary>
    void ObjectFields(MCSaveArchive& a, MCBaseObject& object)
    {
        MCSaveFields::Object(a, object);
    }

    /// <summary>
    /// The earthquakes the mission's events have started and that aren't over: each its time, strength, place and radius.
    /// None are written while there are none, and any number is read: a mission's events may start thousands at once.
    /// </summary>
    void Quakes(MCSaveArchive& a)
    {
        constexpr std::string_view Name = "Quakes";
        constexpr size_t Each = 5;
        std::vector<float> values;

        if (a.Writing())
        {
            for (const MCEarthquake::MCQuake& quake : MCEarthquake::Unfinished())
            {
                const MCVector2D centre = quake.Centre.value_or(MCVector2D(0.0f, 0.0f));
                values.insert(values.end(), {quake.Time, quake.Strength, centre.X, centre.Y, quake.Radius});
            }

            if (!values.empty())
            {
                a.Value(Name, values);
            }

            return;
        }

        a.Value(Name, values);
        const bool fits =
            values.size() % Each == 0 && std::ranges::all_of(values, [](float value) { return std::isfinite(value); });
        a.Expect(Name, fits);

        for (size_t i = 0; fits && i < values.size(); i += Each)
        {
            MCEarthquake::Start({.Time = values[i],
                                 .Strength = std::clamp(values[i + 1], 0.0f, 1.0f),
                                 .Centre = MCVector2D(values[i + 2], values[i + 3]),
                                 .Radius = std::max(values[i + 4], 0.0f)});
        }
    }

    /// <summary>The values that stand by themselves.</summary>
    void Globals(MCSaveArchive& a)
    {
        a.Value("Turn", Turn);
        a.Value("ScenarioTime", ScenarioTime);
        a.Value("ActualTime", ActualTime);
        a.Value("FrameLength", FrameLength);
        a.Value("ScenarioResult", ScenarioResult);
        a.Value("ScenarioEndTurn", ScenarioEndTurn);
        a.Value("NumMarines", NumMarines);
        a.Value("NumCameraDrones", NumCameraDrones);
        a.Value("LastMoveCalcErr", LastMoveCalcErr);
        a.Value("InCombat", InCombat);
        // The limit it was dropped under: the tons left of it are paid at the end.
        a.Value("MaxDeployTonnage", MaxDeployTonnage);
        Quakes(a);
    }

    /// <summary>Everything but which objects there are, through either way: the same order for both.</summary>
    void State(MCSaveArchive& a, const std::vector<MCSavedObject>& objects)
    {
        if (a.Section("battle"))
        {
            Globals(a);
        }

        // The pools first, each record there for what follows to point at.
        if (a.Section("sensors"))
        {
            MCSaveFields::Fields(a, SensorSystemManager());
        }

        if (a.Section("contacts"))
        {
            MCSaveFields::Fields(a, PotentialContactManager());
        }

        if (MCGameContext::Current().HasTrainManager() && a.Section("trains"))
        {
            MCSaveFields::Fields(a, TrainManager());
        }

        if (a.Section("paths"))
        {
            MCSaveFields::Fields(a, PathManager());
        }

        for (const MCSavedObject& object : objects)
        {
            if (a.Section(object.Key))
            {
                ObjectFields(a, *object.Object);
            }
        }

        for (int32_t id = 0; const std::shared_ptr<MCSensorSystem> sensor = MCSaveFields::Sensor(id); id++)
        {
            if (a.Section(std::format("sensor {}", id)))
            {
                MCSaveFields::Fields(a, *sensor);
            }
        }

        for (int32_t id = 0; const std::shared_ptr<MCPotentialContact> contact = MCSaveFields::Contact(id); id++)
        {
            if (a.Section(std::format("contact {}", id)))
            {
                MCSaveFields::Fields(a, *contact);
            }
        }

        if (MCGameContext::Current().HasTrainManager())
        {
            for (size_t i = 0; i < MCSaveFields::Trains().size(); i++)
            {
                if (a.Section(std::format("train {}", i)))
                {
                    MCSaveFields::Fields(a, *MCSaveFields::Trains()[i]);
                }
            }
        }

        for (uint32_t i = 1; i <= Scenario()->NumWarriors(); i++)
        {
            if (const std::shared_ptr<MCMechWarrior> pilot = Scenario()->Warrior(i);
                pilot != nullptr && a.Section(std::format("pilot {}", i)))
            {
                MCSaveFields::Fields(a, *pilot);
            }
        }

        for (int32_t i = 0; i < MCForces::NumTeams; i++)
        {
            if (const std::shared_ptr<MCTeam> team = Forces().Team(i);
                team != nullptr && a.Section(std::format("team {}", i)))
            {
                MCSaveFields::Fields(a, *team);
            }
        }

        for (size_t i = 0; i < Forces().Commanders.size(); i++)
        {
            MCCommander& commander = *Forces().Commanders[i];

            if (a.Section(std::format("commander {}", i)))
            {
                MCSaveFields::Fields(a, commander);
            }

            for (size_t group = 0; group < commander.Groups.size(); group++)
            {
                if (a.Section(std::format("group {}.{}", i, group)))
                {
                    MCSaveFields::Fields(a, *commander.Groups[group]);
                }
            }
        }

        if (a.Section("mission"))
        {
            MCSaveFields::Fields(a, *Scenario());
        }

        if (a.Section("movement map"))
        {
            MCSaveFields::Fields(a, GameMap());
        }

        if (a.Section("doors"))
        {
            MCSaveFields::Fields(a, GlobalMoveMap());
        }

        if (a.Section("object map"))
        {
            MCSaveFields::Fields(a, GameObjectMap());
        }

        if (a.Section("seen"))
        {
            MCSaveFields::Fields(a, *Terrain());
        }

        if (a.Section("fires"))
        {
            MCSaveFields::Fields(a, EffectSystem());
        }

        if (a.Section("craters"))
        {
            MCSaveFields::Fields(a, CraterManager());
        }

        if (a.Section("brain schedule"))
        {
            MCSaveFields::Fields(a, MCMechWarrior::BrainSchedule);
        }

        MCSaveFields::Scripts(a);

        if (a.Section("reserved cells"))
        {
            MCSaveFields::Reservations(a);
        }

        // Last, as making anything above takes numbers of its own.
        if (a.Section("numbers"))
        {
            MCSaveFields::Numbers(a);
        }
    }

    /// <summary>What goes between a battle's parts, and each thing's own.</summary>
    void CheckAll(MCSaveArchive& a, const std::vector<MCSavedObject>& objects)
    {
        MCSaveFields::Check(a);

        for (const MCSavedObject& object : objects)
        {
            a.Section(object.Key);
            MCSaveFields::Check(a, *object.Object);
        }
    }

    /// <summary>The mission's own objects as its load made them, taken off every list, by part and type.</summary>
    class MCFreshObjects
    {
    public:
        MCFreshObjects()
        {
            TakeFrom(*ObjectList());
            TakeFrom(*Scenario()->ScenarioObjectList);
        }

        /// <summary>The next of that part and type, or the unit at that place among the mission's; or null.</summary>
        std::shared_ptr<MCBaseObject> Take(int32_t part, int32_t type, int32_t place)
        {
            const auto found = _Objects.find({part, type, place});

            if (found == _Objects.end() || found->second.empty())
            {
                return nullptr;
            }

            std::shared_ptr<MCBaseObject> object = std::move(found->second.front());
            found->second.pop_front();
            return object;
        }

        /// <summary>What the battle no longer had goes, as a list lets go of it.</summary>
        void DropRest()
        {
            for (auto& [key, objects] : _Objects)
            {
                for (const std::shared_ptr<MCBaseObject>& object : objects)
                {
                    object->MarkRemoved();
                }
            }

            _Objects.clear();
        }

    private:
        void TakeFrom(const MCObjectQueue& queue)
        {
            for (const std::shared_ptr<MCObjectList>& list : queue.Lists())
            {
                std::vector<std::shared_ptr<MCBaseObject>> objects(list->begin(), list->end());

                for (std::shared_ptr<MCBaseObject>& object : objects)
                {
                    list->Release(*object);
                    std::deque<std::shared_ptr<MCBaseObject>>& same =
                        _Objects[{object->PartId, TypeOf(*object), PlaceOf(*object)}];
                    same.push_back(std::move(object));
                }

                list->Compact();
            }
        }

        std::map<std::tuple<int32_t, int32_t, int32_t>, std::deque<std::shared_ptr<MCBaseObject>>> _Objects;
    };

    /// <summary>An object made in the battle, made again: a marine or a crew with its gear, all else by its type.</summary>
    std::shared_ptr<MCBaseObject> Make(int32_t type, int32_t part)
    {
        std::shared_ptr<MCGameObject> object = CreateObject(type);

        if (object == nullptr)
        {
            return nullptr;
        }

        if (IsMoverClass(object->ObjectClass))
        {
            // No other unit is made in a battle: the rest are the mission's own.
            if (type != DefaultPilotId)
            {
                return nullptr;
            }

            LoadMarineProfile(static_cast<MCMover&>(*object));
            // As LetOutBuildingMarines and CreateVehiclePilot set them: a brain's, on foot.
            constexpr int32_t ByBrain = 2;
            constexpr int32_t OnFoot = 3;
            object->SetControl(ByBrain, OnFoot, -1);
        }

        if (HasPart(part))
        {
            object->SetPartId(part);
        }

        return object;
    }

    /// <summary>The save's section of the mission as its file has it, which a later release may have changed.</summary>
    constexpr std::string_view MissionSection = "mission's own";
    constexpr std::string_view UnitsLine = "Units";
    /// <summary>The section listing the battle's objects, a line each: its key, then its type, part and place.</summary>
    constexpr std::string_view ObjectsSection = "objects";

    /// <summary>The units the mission's file lists: each one's type, profile and pilot.</summary>
    std::string MissionsUnits()
    {
        std::string units;

        for (const MCPart& part : Scenario()->Parts)
        {
            MCSaveText::PutWord(units, std::format("{}/{}/{}", part.ObjNumber, part.ProfileName, part.Pilot));
        }

        return units;
    }

    MCOptionalRef<const MCObjectQueue> QueueNamed(std::string_view name)
    {
        if (name == BattleLists)
        {
            return *ObjectList();
        }

        return name == WaitingLists ? MCOptionalRef<const MCObjectQueue>(*Scenario()->ScenarioObjectList)
                                    : std::nullopt;
    }
}

auto MCBattleSave::Write() -> std::string
{
    return Written().Text;
}

auto MCBattleSave::Written() -> MCWritten
{
    const MCBattleObjects objects;
    MCSaveWriter writer;
    writer.Section(MissionSection);
    writer.Line(UnitsLine, MissionsUnits());
    writer.Section(ObjectsSection);

    for (const MCSavedObject& object : objects.All())
    {
        writer.Line(object.Key, std::format("{} {} {}", object.Type, object.Part, PlaceOf(*object.Object)));
    }

    writer.Section("lists");

    for (const auto& [name, keys] : objects.Lists())
    {
        writer.Line(name, keys);
    }

    MCSaveArchive archive(writer, objects.Keys());
    State(archive, objects.All());
    MCSaveFields::View(archive);
    std::vector<std::string> misfits = archive.Misfits();
    // (What a load checks between its parts has no lines of its own: what it begins is left.)
    MCSaveWriter aside;
    MCSaveArchive between(aside, objects.Keys());
    CheckAll(between, objects.All());
    std::ranges::copy(between.Misfits(), std::back_inserter(misfits));

    for (const std::string& misfit : misfits)
    {
        SDL_Log("The battle saved would be refused: %s", misfit.c_str());
    }

    return {.Text = writer.Take(), .Misfits = std::move(misfits)};
}

auto MCBattleSave::Read(std::string_view text) -> std::expected<MCSaveKeys, MCSaveFailure>
{
    MCSaveReader reader(text);

    // A unit more or fewer, or of another kind, moves every pilot's, sensor's and contact's number after it.
    const std::optional<std::string_view> units =
        reader.Section(MissionSection) ? reader.Find(UnitsLine) : std::nullopt;

    if (units != MissionsUnits())
    {
        return std::unexpected(
            MCSaveFailureAt(MCSaveFault::OtherUnits, MissionSection, UnitsLine, "its mission has other units now"));
    }

    MCSaveKeys keys;
    std::vector<MCSavedObject> objects;

    {
        MCFreshObjects fresh;

        // Refused on the way, what was taken from the lists goes as a list lets go of it, before the mission does.
        const auto refuse = [&fresh, &objects](MCSaveFailure failure) -> std::expected<MCSaveKeys, MCSaveFailure>
        {
            for (const MCSavedObject& object : objects)
            {
                object.Object->MarkRemoved();
            }

            fresh.DropRest();
            MCSaveFields::Sever();
            return std::unexpected(std::move(failure));
        };

        for (const auto& [key, value] : reader.Lines(ObjectsSection))
        {
            std::string_view words = value;
            int64_t type = 0;
            int64_t part = 0;
            int64_t place = 0;

            if (!MCSaveText::Take(words, type) || !MCSaveText::Take(words, part) || !MCSaveText::Take(words, place))
            {
                return refuse(MCSaveFailureAt(MCSaveFault::ObjectLine, ObjectsSection, MCSaveReportSection(key),
                                              std::format("[objects] {} can't be read: \"{}\"", key, value)));
            }

            MCSavedObject object{
                .Key = std::string(key), .Type = static_cast<int32_t>(type), .Part = static_cast<int32_t>(part)};
            object.Object = HasPart(object.Part) || place > 0
                                ? fresh.Take(object.Part, object.Type, static_cast<int32_t>(place))
                                : nullptr;

            if (object.Object == nullptr)
            {
                object.Object = Make(object.Type, object.Part);
            }

            if (object.Object == nullptr)
            {
                return refuse(MCSaveFailureAt(MCSaveFault::NoObject, ObjectsSection, MCSaveReportSection(key),
                                              std::format("{}: no object of type {} can be made", key, type)));
            }

            keys.Add(object.Object, object.Key);
            objects.push_back(std::move(object));
        }

        fresh.DropRest();
    }

    for (const auto& [name, value] : reader.Lines("lists"))
    {
        const size_t dot = name.find('.');
        const MCOptionalRef<const MCObjectQueue> queue = QueueNamed(name.substr(0, dot));

        if (!queue.has_value() || dot == std::string_view::npos)
        {
            continue;
        }

        std::shared_ptr<MCObjectList> list = queue->get().FindList(name.substr(dot + 1));

        if (list == nullptr && queue->get().Lists().empty())
        {
            continue;
        }

        if (list == nullptr)
        {
            list = ObjectList()->FindOrAddList(name.substr(dot + 1));
        }

        for (std::string_view words = value; !words.empty();)
        {
            if (std::shared_ptr<MCBaseObject> object = keys.Object(MCSaveText::Word(words)))
            {
                list->Add(std::move(object));
            }
        }
    }

    MCSaveArchive archive(reader, keys);
    State(archive, objects);

    if (!archive.Error())
    {
        CheckAll(archive, objects);
    }

    if (archive.Error())
    {
        MCSaveFields::Sever();
        return std::unexpected(*archive.Error());
    }

    return keys;
}

auto MCBattleSave::ReadView(std::string_view text, const MCSaveKeys& keys) -> std::expected<void, MCSaveFailure>
{
    MCSaveReader reader(text);
    MCSaveArchive archive(reader, keys);
    MCSaveFields::View(archive);
    return archive.Error() ? std::expected<void, MCSaveFailure>(std::unexpected(*archive.Error()))
                           : std::expected<void, MCSaveFailure>();
}
