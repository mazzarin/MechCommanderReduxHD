#include "stdafx.h"
#include "main/MCMapTrial.h"
#include "abl/MCAblModule.h"
#include "ai/MCMoveGeometry.h"
#include "gui/MCGuiCallback.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiStartup.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCScreenChange.h"
#include "gui/MCScreenFlow.h"
#include "lib/MCFatal.h"
#include "lib/MCThreadKeeper.h"
#include "logistics/MCAddedMaps.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCMenuScreens.h"
#include "main/MCFanCampaign.h"
#include "main/MCGameContext.h"
#include "main/MCGameSession.h"
#include "main/MCHdSettings.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCMissionGlobals.h"
#include "main/MCPrefs.h"
#include "main/MCPreviewMap.h"
#include "main/MCSystemConfig.h"
#include "mission/MCEventsScript.h"
#include "mission/MCMission.h"
#include "mission/MCOrdersScript.h"
#include "mission/MCScenario.h"
#include "network/MCIntroNote.h"
#include "network/MCMapNeeds.h"
#include "network/MCMapUnits.h"
#include "network/MCMatchFeatures.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCMover.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCTeam.h"
#include "platform/MCFileSystem.h"
#include "platform/MCManualClock.h"
#include "platform/MCUtf8Path.h"
#include "platform/MCWindows1252.h"
#include "save/MCMissionLaunch.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlSystem.h"

namespace
{
    constexpr int32_t FramesPerSecond = 15;
    constexpr uint64_t NanosecondsPerSecond = 1'000'000'000;
    /// <summary>The frames a trial's mission may take to be under way, before the trial gives up on it.</summary>
    constexpr int32_t MostFramesToStart = 6000;
    /// <summary>
    /// When the trial looks at the mission: as each second ends, so what comes in a second is told with that second.
    /// </summary>
    constexpr float FirstLook = 0.9f;
    constexpr float SecondsBetweenLooks = 1.0f;
    /// <summary>
    /// A solo mission's force is sent at the nearest enemy at the second look, past the start-up's turns, and at every
    /// fifth from there.
    /// </summary>
    constexpr int32_t LooksBetweenOrders = 5;
    constexpr int32_t LookOfOrders = 2;
    /// <summary>By when units in ambush have shut down, in seconds: that isn't told, as they start so.</summary>
    constexpr float InAmbush = 2.0f;
    /// <summary>The most of the game's own checks that a report tells of.</summary>
    constexpr size_t MostNoted = 50;
    /// <summary>The exit codes of a trial that can't start, and of one that ended itself, stuck.</summary>
    constexpr int CantStart = 1;
    constexpr int Stuck = 2;
    /// <summary>What a trial has over its longest time (MCTrialAsked::Longest) for the program that started it to end it.</summary>
    constexpr std::chrono::seconds TimeToBeStopped{30};
    /// <summary>The 'Mech and MechWarrior a solo mission's force gets when none of its own can drop.</summary>
    constexpr std::string_view StandInMech = "PM206100";
    constexpr std::string_view StandInPilot = "PMW00074";
    /// <summary>SDL's driver that plays nothing.</summary>
    constexpr const char* SilentDriver = "dummy";
    /// <summary>A unit's status, as the scripts have it.</summary>
    constexpr int32_t StatusDisabled = 1;
    constexpr int32_t StatusDestroyed = 2;
    constexpr int32_t StatusShutDown = 5;

    /// <summary>Where a trial is.</summary>
    enum class MCPhase : uint8_t
    {
        /// <summary>A solo mission's: the game on its way to its main menu.</summary>
        Booting,
        /// <summary>The mission loading.</summary>
        Starting,
        Playing,
        Over,
    };

    /// <summary>A unit as the trial last saw it.</summary>
    struct MCSeenUnit
    {
        std::string Name;
        int32_t Side = MCMapSide::Neutral;
        bool IsPlayers = false;
        std::string_view State;
        MCVector3D At;
        float Went = 0.0f;
        /// <summary>The order it's on, of a unit with several (MCOrdersScriptOrder).</summary>
        int32_t Order = 1;
        /// <summary>How often an event has given it orders, which may be those it's on already.</summary>
        int32_t Told = 0;
    };

    /// <summary>One of the mission's events as the trial last saw it: how often it had happened and been stopped.</summary>
    struct MCSeenEvent
    {
        int32_t Times = 0;
        int32_t Stops = 0;
    };

    /// <summary>A building, a wall or a bridge as the trial last saw it.</summary>
    struct MCSeenBuilding
    {
        bool IsGone = false;
        bool IsCaptured = false;
        int32_t Alignment = 0;
    };

    /// <summary>The state a unit is in, as the report says it.</summary>
    std::string_view StateOf(MCMover& unit)
    {
        if (unit.HasWithdrawn())
        {
            return MCTrialState::Withdrew;
        }

        switch (unit.Status)
        {
            case StatusDisabled:
                return MCTrialState::Disabled;
            case StatusDestroyed:
                return MCTrialState::Destroyed;
            case StatusShutDown:
                return MCTrialState::ShutDown;
            default:
                return unit.GetExists() != 0 ? MCTrialState::InPlay : MCTrialState::Waiting;
        }
    }

    /// <summary>What happened to a unit whose state was <paramref name="before"/> and is <paramref name="now"/>.</summary>
    MCTrialEvent EventOf(std::string_view before, std::string_view now)
    {
        if (now == MCTrialState::Disabled)
        {
            return MCTrialEvent::Disabled;
        }

        if (now == MCTrialState::Destroyed)
        {
            return MCTrialEvent::Destroyed;
        }

        if (now == MCTrialState::Withdrew)
        {
            return MCTrialEvent::Withdrew;
        }

        if (now == MCTrialState::ShutDown)
        {
            return MCTrialEvent::ShutDown;
        }

        return before == MCTrialState::Waiting ? MCTrialEvent::Arrived : MCTrialEvent::StartedUp;
    }

    /// <summary>The map cell of a place in play: its column, then its row.</summary>
    std::array<int32_t, 2> CellOf(const MCVector3D& place)
    {
        const float half = WorldUnitsMapSide / 2.0f;
        return {static_cast<int32_t>(std::floor((place.X + half) / MetersPerCell())),
                static_cast<int32_t>(std::floor((half - place.Y) / MetersPerCell()))};
    }

    float CellsBetween(const MCVector3D& a, const MCVector3D& b)
    {
        return std::hypot(a.X - b.X, a.Y - b.Y) / MetersPerCell();
    }

    /// <summary>What the game calls a unit: its type, and a player's unit's MechWarrior.</summary>
    std::string NameOf(MCMover& unit, bool isPlayers)
    {
        // The game has no name for one: it shows "No Name".
        if (unit.ObjectClass == MCObjectClass::Elemental)
        {
            return "Elemental";
        }

        const std::shared_ptr<MCMechWarrior> pilot = isPlayers ? unit.GetPilot() : nullptr;
        return pilot != nullptr && !pilot->Callsign.empty()
                   ? std::format("{} ({})", unit.GetIfaceName(), pilot->Callsign)
                   : std::string(unit.GetIfaceName());
    }

    /// <summary>The map's side with an alignment in play: a match's teams, or a solo mission's player and enemy.</summary>
    int32_t SideOf(int32_t alignment)
    {
        constexpr int32_t InnerSphere = 1;
        constexpr int32_t Clans = -1;
        return alignment == InnerSphere            ? MCMapSide::Team1
               : alignment == Clans                ? MCMapSide::Team2
               : alignment == MCRenegadesAlignment ? MCMapSide::Third
                                                   : MCMapSide::Neutral;
    }

    /// <summary>The map's side a unit is on.</summary>
    int32_t SideOf(MCMover& unit)
    {
        // A match's third side has its ally's alignment where it fights alongside a team.
        return unit.GetCommanderId() == MCForces::RenegadesCommander ? MCMapSide::Third : SideOf(unit.GetAlignment());
    }

    /// <summary>
    /// Whether the trial tells of a map object: a building, a turret, a gate, a wall or a bridge, not a tree or a mark.
    /// </summary>
    bool IsReported(const MCBaseObject& object)
    {
        switch (object.ObjectClass)
        {
            case MCObjectClass::Building:
            case MCObjectClass::TreeBuilding:
            case MCObjectClass::TerrainObject:
            case MCObjectClass::Turret:
            case MCObjectClass::Gate:
                return object.PartId >= MCObjectList::FirstListedPartId;
            case MCObjectClass::MiscTerrainObject:
                return static_cast<const MCMiscTerrainObject&>(object).Kind != MCMiscTerrainKind::Forest &&
                       object.PartId >= MCObjectList::FirstListedPartId;
            default:
                return false;
        }
    }

    /// <summary>
    /// Whether <paramref name="building"/> has been destroyed. A wall or a bridge that the map has broken is disabled from
    /// its first turn, which comes with a unit or the view near it: only one that fell since is gone.
    /// </summary>
    bool IsGone(MCGameObject& building)
    {
        return building.ObjectClass == MCObjectClass::MiscTerrainObject
                   ? static_cast<const MCMiscTerrainObject&>(building).Destroyed
                   : building.IsDisabled() != 0;
    }

    class MCTrial
    {
    public:
        explicit MCTrial(const MCTrialAsked& asked)
            : _Asked(asked)
            , _Report(MCFileSystem::FromUtf8(asked.Report), std::ios::binary | std::ios::trunc)
            , _Clock(MCGameContext::Current().SetClock(std::make_unique<MCManualClock>()))
            , _Callback(std::make_shared<MCGuiCallback>())
        {
            // The screens' wipes draw until some time has passed.
            _Clock.AdvanceOnPresent();
        }

        bool CanReport() const { return _Report.good(); }

        void Arm()
        {
            // Nobody watches it: each frame as soon as the last.
            GVSync = false;

            if (_Asked.Solo)
            {
                MCIntroNote::SkipIntro = true;
            }
            else
            {
                MCPreviewMap::Arm(_Asked.Name);
                _Phase = MCPhase::Starting;
            }

            _Callback->SetExec(Frame);
            GuiSystem().AddCallback(_Callback);
        }

        void Begin()
        {
            if (_Phase != MCPhase::Starting)
            {
                return;
            }

            _Phase = MCPhase::Playing;
            Write({.Event = MCTrialEvent::Started});
            LookAtUnits(true);
            LookAtBuildings(true);

            for (int32_t number = 0; Scenario()->Objectives.IsValid(number); number++)
            {
                _Objectives.push_back(MCScenarioObjective::Pending);
            }

            LookAtObjectives();
        }

        void TakeResult(uint32_t result)
        {
            if (result != 0 && !_Result.has_value())
            {
                _Result = static_cast<int32_t>(result);
                Write({.Event = MCTrialEvent::Result, .Number = _Result});
            }
        }

        void Stop(std::string_view why)
        {
            // Only what stopped it: what the game says as it goes down after that is no news.
            if (_Phase != MCPhase::Over)
            {
                Write({.Event = MCTrialEvent::Stopped, .Why = std::string(why)});
                _Phase = MCPhase::Over;
            }
        }

        /// <summary>A check of the game's that failed as it played: each is told of once, however often it fails.</summary>
        void NoteOnce(std::string_view what)
        {
            if (_Noted.size() < MostNoted && _Noted.emplace(what).second)
            {
                Note(std::string(what));
            }
        }

    private:
        /// <summary>The trial's work at each frame of the game's (a callback has no object to call).</summary>
        static void Frame();

        void Step()
        {
            _Clock.Advance(NanosecondsPerSecond / FramesPerSecond);

            switch (_Phase)
            {
                case MCPhase::Booting:
                {
                    if (AtMainMenu())
                    {
                        LaunchSolo();
                        _Phase = MCPhase::Starting;
                    }

                    CountToStart();
                    break;
                }
                case MCPhase::Starting:
                    CountToStart();
                    break;
                case MCPhase::Playing:
                    PlayFrame();
                    break;
                case MCPhase::Over:
                    break;
            }
        }

        static bool AtMainMenu()
        {
            return Mission() != nullptr && Mission()->State == MCMissionState::Logistics &&
                   MCMenuScreens::Top() == MCMenuScreens::Main() && !MCScreenChange::Running() &&
                   !MCScreenFlow::Waiting();
        }

        void CountToStart()
        {
            if (++_FramesToStart > MostFramesToStart)
            {
                Stop("the mission never started");
                KillTheGame(CantStart);
            }
        }

        void Note(const std::string& what) { Write({.Event = MCTrialEvent::Note, .Why = what}); }

        /// <summary>The solo mission's briefing up, its force in the drop, and BEGIN MISSION.</summary>
        void LaunchSolo()
        {
            const MCMissionLaunch launch{.SoloFile = _Asked.Name};

            if (const std::expected<void, std::string> campaign = launch.PutBackCampaign(); !campaign.has_value())
            {
                Stop(campaign.error());
                KillTheGame(CantStart);
            }

            GlobalLog()->SetUpBriefingScreen();
            FillForce();

            if (DeployReady() == 0)
            {
                DeployStandIn();
            }

            if (const MCDeploy::MCBegin begun = MCDeploy::Begin(); begun != MCDeploy::MCBegin::Ready)
            {
                Stop(begun == MCDeploy::MCBegin::TooManyUnits ? MCDeploy::TooManyUnitsText()
                                                              : std::string("BEGIN MISSION refuses its force"));
                KillTheGame(CantStart);
            }
        }

        /// <summary>What the player starts with put in the force while it has room: the 'Mechs, then the vehicles.</summary>
        static void FillForce()
        {
            MCMechBay::CrewSpares();

            // A copy of the list: a vehicle that joins the force leaves it.
            for (const std::shared_ptr<MCLogVehicle>& vehicle : std::vector(GlobalLog()->VehicleList->Vehicles))
            {
                if (!MCMechBay::JoinForce(*vehicle))
                {
                    break;
                }
            }
        }

        /// <summary>The units ready to drop put into the drop while they fit.</summary>
        /// <returns>How many went in.</returns>
        static size_t DeployReady()
        {
            size_t deployed = 0;

            for (const std::shared_ptr<MCLogPart>& unit : MCDeploy::ReadyUnits())
            {
                if (MCDeploy::Fits(*unit) && MCDeploy::Lift(*unit) == MCDeploy::MCRefusal::None)
                {
                    deployed += MCDeploy::Send(*unit, std::nullopt) == MCDeploy::MCRefusal::None ? 1 : 0;
                }
            }

            return deployed;
        }

        /// <summary>A force with nothing to drop: the heaviest limit it needs for what it has, or a 'Mech of the game's.</summary>
        void DeployStandIn()
        {
            std::vector<std::shared_ptr<MCLogPart>> ready = MCDeploy::ReadyUnits();
            const auto cantDrop = [](const std::shared_ptr<MCLogPart>& unit)
            { return MCDeploy::CantDrop(*unit) != MCDeploy::MCRefusal::None; };
            std::erase_if(ready, cantDrop);

            if (ready.empty())
            {
                GlobalLog()->MechList->AddMech(StandInMech, false, false, true);
                GlobalLog()->WarriorList->AddWarrior(StandInPilot, false);
                MCMechBay::CrewSpares();
                ready = MCDeploy::ReadyUnits();
                std::erase_if(ready, cantDrop);
                Note(std::format("The player starts with no unit that can drop: the trial gave them {}.",
                                 ready.empty() ? "one" : ready.front()->FileName));
            }

            if (!ready.empty() && !MCDeploy::Fits(*ready.front()))
            {
                Note(std::format(
                    "None of the player's units is within the drop weight of {} tons: the trial let one drop.",
                    MaxDeployTonnage));
                MaxDeployTonnage = static_cast<int32_t>(std::ceil(ready.front()->CurTonnage));
            }

            DeployReady();
        }

        void PlayFrame()
        {
            const bool isOver = (_Asked.Solo && _Result.has_value()) || Now() >= static_cast<float>(_Asked.Seconds);

            if (!isOver && Now() < _NextLook)
            {
                return;
            }

            _NextLook += SecondsBetweenLooks;
            LookAtUnits(false);
            LookAtBuildings(false);
            LookAtObjectives();
            LookAtEvents();

            if (isOver)
            {
                End();
            }

            if (++_Looks % LooksBetweenOrders == LookOfOrders && _Asked.Attack)
            {
                AttackNearest();
            }
        }

        void LookAtUnits(bool isFirst)
        {
            for (int32_t part = MCMover::FirstPartId; part < MCMover::EndPartId; part++)
            {
                // The crews that get out of a dead vehicle or building on foot are nobody's units.
                if (const std::shared_ptr<MCMover> unit = GetMoverFromPartId(part);
                    unit != nullptr && unit->IsMarine() == 0)
                {
                    LookAtUnit(part, *unit, isFirst);
                }
            }
        }

        void LookAtUnit(int32_t part, MCMover& unit, bool isFirst)
        {
            const std::string_view state = StateOf(unit);
            const auto [found, isNew] = _Units.try_emplace(part);
            MCSeenUnit& seen = found->second;

            if (isNew)
            {
                seen.IsPlayers = _Asked.Solo && unit.GetTeam() == HomeTeam();
                seen.Name = NameOf(unit, seen.IsPlayers);
                seen.Side = SideOf(unit);
                seen.State = isFirst ? state : MCTrialState::Waiting;
                seen.At = unit.Position;

                if (isFirst)
                {
                    WriteUnit(MCTrialEvent::Unit, part, seen);
                }
            }

            // One that comes in is put where it comes in, not gone there.
            if (seen.State != MCTrialState::Waiting)
            {
                seen.Went += CellsBetween(seen.At, unit.Position);
            }

            seen.At = unit.Position;

            if (state != seen.State)
            {
                const MCTrialEvent event = EventOf(seen.State, state);
                seen.State = state;

                if (event != MCTrialEvent::ShutDown || Now() >= InAmbush)
                {
                    WriteUnit(event, part, seen);
                }
            }

            LookAtOrder(part, unit, seen);
        }

        /// <summary>The order a unit with the mission's own script is on, when it has gone on to another since.</summary>
        void LookAtOrder(int32_t part, MCMover& unit, MCSeenUnit& seen)
        {
            const std::shared_ptr<MCMechWarrior> pilot = unit.GetPilot();

            if (pilot == nullptr || pilot->Brain == nullptr)
            {
                return;
            }

            const std::optional<int32_t> cause = pilot->Brain->StaticInteger(MCOrdersScriptCause);
            const std::optional<int32_t> order = pilot->Brain->StaticInteger(MCOrdersScriptOrder);

            // None before the unit's first turn.
            if (!cause.has_value() || order.value_or(0) < 1)
            {
                return;
            }

            const int32_t told = pilot->Brain->StaticInteger(MCOrdersScriptTold).value_or(0);
            const bool isSame = std::exchange(seen.Order, *order) == *order;

            if (std::exchange(seen.Told, told) == told && isSame)
            {
                return;
            }

            Write({.Event = MCTrialEvent::NextOrder,
                   .Part = part,
                   .Name = seen.Name,
                   .Side = seen.Side,
                   .IsPlayers = seen.IsPlayers,
                   .Cell = CellOf(seen.At),
                   .Number = order,
                   .Condition = cause});
        }

        void LookAtBuildings(bool isFirst)
        {
            for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
            {
                for (const std::shared_ptr<MCBaseObject> object : *list)
                {
                    if (IsReported(*object))
                    {
                        LookAtBuilding(static_cast<MCGameObject&>(*object), isFirst);
                    }
                }
            }
        }

        void LookAtBuilding(MCGameObject& building, bool isFirst)
        {
            const MCSeenBuilding now{.IsGone = IsGone(building),
                                     .IsCaptured = building.IsCaptured() != 0,
                                     .Alignment = building.GetAlignment()};
            const auto [found, isNew] = _Buildings.try_emplace(building.PartId, now);
            const MCSeenBuilding before = std::exchange(found->second, now);
            const auto write = [&](MCTrialEvent event)
            {
                Write({.Event = event,
                       .Part = building.PartId,
                       .Side = SideOf(now.Alignment),
                       .Cell = CellOf(building.PlacedPosition())});
            };

            if (isFirst || isNew)
            {
                return;
            }

            if (now.IsGone && !before.IsGone)
            {
                write(MCTrialEvent::Destroyed);
            }

            // Not told by its side, which an event can give to another without a capture.
            else if (now.IsCaptured && !before.IsCaptured)
            {
                write(MCTrialEvent::Captured);
            }
        }

        void LookAtObjectives()
        {
            for (size_t number = 0; number < _Objectives.size(); number++)
            {
                const MCScenarioObjective& objective = Scenario()->Objectives[static_cast<int32_t>(number)];

                if (objective.Status != std::exchange(_Objectives[number], objective.Status))
                {
                    Write({.Event = MCTrialEvent::Objective,
                           .Name = MCWindows1252::Utf8Of(objective.Name),
                           .Number = static_cast<int32_t>(number),
                           .State =
                               std::string(objective.Status == MCScenarioObjective::Succeeded ? MCTrialState::Done
                                           : objective.Status == MCScenarioObjective::Failed ? MCTrialState::Failed
                                                                                             : MCTrialState::Waiting)});
                }
            }
        }

        /// <summary>The player's force sent at the enemy unit nearest each.</summary>
        static void AttackNearest()
        {
            const std::shared_ptr<MCTeam> home = HomeTeam();
            const std::shared_ptr<MCTeam> enemy = home == InnerSphereTeam() ? ClanTeam() : InnerSphereTeam();

            if (home == nullptr || enemy == nullptr)
            {
                return;
            }

            const auto isInPlay = [](const std::shared_ptr<MCMover>& unit)
            { return unit != nullptr && unit->GetExistsAndAwake() != 0 && unit->IsDisabled() == 0; };

            for (const std::shared_ptr<MCMover>& unit : home->GetRoster())
            {
                std::shared_ptr<MCMover> nearest;

                for (const std::shared_ptr<MCMover>& target : enemy->GetRoster())
                {
                    if (isInPlay(unit) && isInPlay(target) &&
                        (nearest == nullptr || CellsBetween(unit->Position, target->Position) <
                                                   CellsBetween(unit->Position, nearest->Position)))
                    {
                        nearest = target;
                    }
                }

                if (nearest != nullptr)
                {
                    SendAt(*unit, nearest);
                }
            }
        }

        /// <summary>
        /// A unit sent at an enemy: to where it stands until the force sees it, then to attack it. A unit sees less far
        /// than some weapons reach, so one sent to attack an enemy out of sight stops in range and never fires.
        /// </summary>
        static void SendAt(MCMover& unit, const std::shared_ptr<MCMover>& enemy)
        {
            MCTacticalOrder order;

            if (unit.LineOfSight(*enemy) != 0)
            {
                order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::AttackObject, 0);
                order.Target = enemy;
                order.AttackParams.Type = 1;
                order.AttackParams.Method = 0;
                order.AttackParams.Range = -1;
                order.AttackParams.Pursue = -1;
            }
            else
            {
                MCWayPathPoint point;
                point.Location = enemy->Position;
                order.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
                order.InitWayPath(std::span(&point, 1));
                order.MoveParams.Wait = 0;
            }

            unit.HandleTacticalOrder(order, 1, 0);
        }

        /// <summary>A count the mission's script keeps of its event <paramref name="place"/>; none past its last event.</summary>
        static std::optional<int32_t> CountOf(size_t place, std::string_view count)
        {
            const std::shared_ptr<MCAblModule>& script = Scenario()->ScenarioBrain;
            return script == nullptr ? std::nullopt : script->StaticInteger(MCEventsScript::VariableOf(place, count));
        }

        void WriteEvent(size_t place, std::string_view state, std::optional<std::string_view> why)
        {
            const int32_t condition = why.has_value() ? CountOf(place, *why).value_or(0) : 0;
            Write({.Event = MCTrialEvent::MissionEvent,
                   .Number = static_cast<int32_t>(place),
                   .State = std::string(state),
                   .Condition = condition > 0 ? std::optional(condition) : std::nullopt});
        }

        /// <summary>The mission's own events (mission/MCEventsScript.h) that happened or were stopped since the last look.</summary>
        void LookAtEvents()
        {
            for (size_t place = 0;; place++)
            {
                const std::optional<int32_t> times = CountOf(place, MCEventCount::Times);

                if (!times.has_value())
                {
                    return;
                }

                if (place == _Events.size())
                {
                    _Events.emplace_back();
                }

                MCSeenEvent& seen = _Events[place];

                if (std::exchange(seen.Times, *times) != *times)
                {
                    WriteEvent(place, MCTrialState::Happened, std::nullopt);
                }

                if (const int32_t stops = CountOf(place, MCEventCount::Stops).value_or(0);
                    std::exchange(seen.Stops, stops) != stops)
                {
                    WriteEvent(place, MCTrialState::StoppedByOnlyIf, MCEventCount::Why);
                }
            }
        }

        [[noreturn]] void End()
        {
            for (size_t place = 0; place < _Events.size(); place++)
            {
                if (_Events[place].Times == 0)
                {
                    // One that was stopped had all of its "when".
                    WriteEvent(place, MCTrialState::Never,
                               _Events[place].Stops == 0 ? std::optional(MCEventCount::Unmet) : std::nullopt);
                }
            }

            for (const auto& [part, unit] : _Units)
            {
                WriteUnit(MCTrialEvent::UnitAtEnd, part, unit);
            }

            Write({.Event = MCTrialEvent::Ended});
            _Phase = MCPhase::Over;
            KillTheGame(0);
        }

        /// <summary>The mission's own time, which its events go by, in seconds.</summary>
        float Now() const { return _Phase == MCPhase::Playing ? ScenarioTime : 0.0f; }

        void WriteUnit(MCTrialEvent event, int32_t part, const MCSeenUnit& unit)
        {
            Write({.Event = event,
                   .Part = part,
                   .Name = unit.Name,
                   .Side = unit.Side,
                   .IsPlayers = unit.IsPlayers,
                   .Cell = CellOf(unit.At),
                   .State = std::string(unit.State),
                   .Went = static_cast<int32_t>(std::lround(unit.Went))});
        }

        void Write(MCTrialLine line)
        {
            line.At = std::floor(Now());
            _Report << line.Text() << '\n' << std::flush;
        }

        MCTrialAsked _Asked;
        std::ofstream _Report;
        MCManualClock& _Clock;
        std::shared_ptr<MCGuiCallback> _Callback;
        MCPhase _Phase = MCPhase::Booting;
        int32_t _FramesToStart = 0;
        int32_t _Looks = 0;
        float _NextLook = FirstLook;
        std::optional<int32_t> _Result;
        std::set<std::string, std::less<>> _Noted;
        std::map<int32_t, MCSeenUnit> _Units;
        std::map<int32_t, MCSeenBuilding> _Buildings;
        /// <summary>The objectives' statuses, by their numbers.</summary>
        std::vector<uint32_t> _Objectives;
        std::vector<MCSeenEvent> _Events;
    };

    std::unique_ptr<MCTrial>& current()
    {
        static std::unique_ptr<MCTrial> instance;
        return instance;
    }

    void MCTrial::Frame()
    {
        current()->Step();
    }

    /// <summary>
    /// Ends the program after <paramref name="time"/>, whatever it's doing: a map can hang the game, and the program that
    /// started it, which would end it, may be gone.
    /// </summary>
    void StopAfter(std::chrono::seconds time)
    {
        // Nothing waits for it: the program ends before it, or by it.
        std::thread(
            [time]
            {
                std::this_thread::sleep_for(time);
                std::_Exit(Stuck);
            })
            .detach();
    }
}

namespace MCMapTrial
{
    int Run(std::span<const std::string_view> words)
    {
        const std::expected<MCTrialAsked, std::string> asked = MCTrialAsked::Read(words);

        if (!asked.has_value())
        {
            SDL_Log("Map trial: %s", asked.error().c_str());
            return CantStart;
        }

        StopAfter(asked->Longest() + TimeToBeStopped);
        // No window, no place in the Mac's Dock, no sound, and no one to answer a message.
        GHiddenWindow = true;
        GNoSound = true;
        MCNoMessageBoxes = true;
        MCFatalHook = Stopped;
        MCAssertHook = [](std::string_view report, const std::source_location&) { current()->NoteOnce(report); };
        SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, SilentDriver);
        current() = std::make_unique<MCTrial>(*asked);

        if (!current()->CanReport())
        {
            SDL_Log("Map trial: %s can't be written", asked->Report.c_str());
            return CantStart;
        }

        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS))
        {
            Stopped(std::format("SDL can't start: {}", SDL_GetError()));
            return CantStart;
        }

        if (!MCRmlFlow::FilesLoad(MCRmlFiles::AppFolder(), Stopped))
        {
            return CantStart;
        }

        MCFileSystem::RaiseOpenFileLimit();
        MCFileSystem::SetGameRoot(MCFileSystem::FromUtf8(asked->GameFolder));
        MCFileSystem::SetUserRoot(MCFileSystem::FromUtf8(asked->UserFolder));
        // The maps in the game's Maps folder, unpacked to the trial's own.
        const MCAddedMaps::MCStarted added = MCAddedMaps::Start(
            {.Game = MCFileSystem::FromUtf8(asked->GameFolder), .User = MCFileSystem::FromUtf8(asked->UserFolder)},
            true, MCAddedMaps::MCWhich::NoCampaigns);

        for (const std::string& note : added.Notes)
        {
            SDL_Log("Added maps: %s", note.c_str());
        }

        MCFileSystem::SetAddedFiles(added.Files);
        MCFanCampaign::Play(std::nullopt);
        MCFanCampaign::Hold();
        // The fixes and options that play as Redux HD's own game does; its looks aren't seen.
        UsePersonalGameplay();
        const int result = RunGame("");
        // A trial that ended has said so: this is a game that quit some other way.
        Stopped("the game quit");
        // As the game's own start ends (Main.cpp): what its threads hold goes before the statics they use.
        MCThreadKeeper::Process().JoinAll();
        MCHdArt::StopReaders();
        FinishPrefsWrites();
        SDL_Quit();
        return result;
    }

    bool Running()
    {
        return current() != nullptr;
    }

    void Arm()
    {
        current()->Arm();
    }

    void Begin()
    {
        current()->Begin();
    }

    void TakeResult(uint32_t result)
    {
        current()->TakeResult(result);
    }

    void Stopped(std::string_view why)
    {
        if (Running())
        {
            current()->Stop(why);
        }
    }
}
