#include "stdafx.h"
#include "BattleState.h"
#include "ai/MCGlobalMap.h"
#include "ai/MCMovePath.h"
#include "ai/MCMovePathManager.h"
#include "ai/MCMoveSystem.h"
#include "ai/MCScenarioMap.h"
#include "abl/MCAblModule.h"
#include "abl/MCAblRuntime.h"
#include "engine/MCByteFlag.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "object/MCArtillery.h"
#include "object/MCBattleMech.h"
#include "object/MCBuilding.h"
#include "object/MCBullet.h"
#include "object/MCCameraDrone.h"
#include "object/MCElemental.h"
#include "object/MCExplosion.h"
#include "object/MCFire.h"
#include "object/MCForces.h"
#include "object/MCGate.h"
#include "object/MCGroundVehicle.h"
#include "object/MCLaser.h"
#include "object/MCMechWarrior.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCObjectList.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCObjectType.h"
#include "object/MCProjectileLaser.h"
#include "object/MCSensorSystem.h"
#include "object/MCTeam.h"
#include "object/MCTerrainObject.h"
#include "object/MCTrainCar.h"
#include "object/MCTree.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTurret.h"
#include "sprite/MCMechActor.h"
#include "sprite/MCPUAppearance.h"
#include "sprite/MCVfxAppearance.h"
#include "terrain/MCMapBlockManager.h"
#include "terrain/MCTerrain.h"

#include <format>
#include <type_traits>

namespace
{
    using MCTestGame::MCStatePart;

    constexpr uint32_t FnvStart = 0x811c9dc5;
    constexpr uint32_t FnvPrime = 0x01000193;

    /// <summary>A state's fields taken one by one: folded into a hash and, when listing, written out by name.</summary>
    class MCStateReader
    {
    public:
        explicit MCStateReader(bool listing) : _Listing(listing) {}

        uint32_t Hash() const { return _Hash; }

        std::string Listing() const { return _Text; }

        /// <summary>The thing whose fields come next: its kind and number (its place, for the listing).</summary>
        void On(std::string_view kind, int32_t number)
        {
            Fold(number);

            if (_Listing)
            {
                _Of = std::format("{} {}", kind, number);
            }
        }

        template <typename T> void Field(std::string_view name, const T& value)
        {
            if constexpr (std::is_enum_v<T>)
            {
                Field(name, std::to_underlying(value));
            }
            else if constexpr (std::is_same_v<T, float>)
            {
                Fold(value);
                Write(name, [&] { return std::format("{} (0x{:08x})", value, std::bit_cast<uint32_t>(value)); });
            }
            else
            {
                static_assert(std::is_integral_v<T>);
                Fold(value);
                Write(name, [&] { return std::format("{}", static_cast<int64_t>(value)); });
            }
        }

        void Field(std::string_view name, const MCVector3D& value)
        {
            Fold(value.X);
            Fold(value.Y);
            Fold(value.Z);
            Write(name,
                  [&]
                  {
                      return std::format("{}, {}, {} (0x{:08x} 0x{:08x} 0x{:08x})", value.X, value.Y, value.Z,
                                         std::bit_cast<uint32_t>(value.X), std::bit_cast<uint32_t>(value.Y),
                                         std::bit_cast<uint32_t>(value.Z));
                  });
        }

        void Field(std::string_view name, const MCFrameOfRef& value)
        {
            Field(name, value.I);
            Field(name, value.J);
            Field(name, value.K);
        }

        /// <summary>Which object <paramref name="value"/> points to: its class, part and type; -1 for none.</summary>
        void Link(std::string_view name, const std::weak_ptr<MCGameObject>& value)
        {
            const std::shared_ptr<MCGameObject> object = LockObject(value);
            const int32_t kind = object != nullptr ? std::to_underlying(object->ObjectClass) : -1;
            const int32_t part = object != nullptr ? static_cast<int32_t>(object->PartId) : -1;
            Fold(kind);
            Fold(part);
            Write(name, [&] { return std::format("class {} part {}", kind, part); });
        }

        template <typename T, size_t N> void Fields(std::string_view name, const std::array<T, N>& values)
        {
            for (const T& value : values)
            {
                Field(name, value);
            }
        }

        /// <summary>A block of bytes: in a listing, its own hash.</summary>
        void Bytes(std::string_view name, std::span<const uint8_t> bytes)
        {
            uint32_t own = FnvStart;

            for (const uint8_t byte : bytes)
            {
                own = (own ^ byte) * FnvPrime;
            }

            Fold(own);
            Write(name, [&] { return std::format("{} bytes, 0x{:08x}", bytes.size(), own); });
        }

    private:
        template <typename T> void Fold(const T& value)
        {
            const auto bytes = std::bit_cast<std::array<uint8_t, sizeof(T)>>(value);

            for (const uint8_t byte : bytes)
            {
                _Hash = (_Hash ^ byte) * FnvPrime;
            }
        }

        template <typename F> void Write(std::string_view name, const F& text)
        {
            if (_Listing)
            {
                _Text += std::format("{}.{} = {}\n", _Of, name, text());
            }
        }

        bool _Listing;
        uint32_t _Hash = FnvStart;
        std::string _Of;
        std::string _Text;
    };

    /// <summary>What every object of the battle has.</summary>
    void ReadObject(MCStateReader& state, MCGameObject& object)
    {
        state.Field("Class", object.ObjectClass);
        state.Field("Type", object.GetObjectType() != nullptr ? object.GetObjectType()->ObjTypeNum : -1);
        state.Field("Position", object.Position);
        state.Field("CollisionsOn", object.CollisionsOn);
        state.Field("Status", object.Status);
        state.Field("Alignment", object.Alignment);
    }

    void ReadBigObject(MCStateReader& state, MCBigGameObject& object)
    {
        ReadObject(state, object);
        state.Field("Damage", object.Damage);
        state.Field("Flags", object.Flags);
        state.Field("CollisionFreeTime", object.CollisionFreeTime);
        state.Field("ExplRadius", object.ExplRadius);
        state.Field("ExplDamage", object.ExplDamage);
        state.Field("CurCV", object.CurCV);
        state.Field("NumAttackers", object.NumAttackers);
    }

    void ReadLegs(MCStateReader& state, const MCMechActor& actor)
    {
        state.Field("CurrentGesture", actor.CurrentGesture);
        state.Field("GestureGoal", actor.GestureGoal);
        state.Field("CurrentStateGesture", actor.CurrentStateGesture);
        state.Field("TransitionStep", actor.TransitionStep);
        state.Field("NextGesture", actor.NextGesture);
        state.Field("InTransition", actor.InTransition);
        state.Field("PlayBackwards", actor.PlayBackwards);
        state.Field("LyingStill", actor.LyingStill);
        state.Field("InCombatMode", actor.InCombatMode);
        state.Field("CombatModeRaising", actor.CombatModeRaising);
        state.Field("CombatModeLowering", actor.CombatModeLowering);

        for (int32_t part = 0; part < MechPartCount; part++)
        {
            state.Field("CurrentFrame", actor.CurrentFrame[static_cast<MCMechPart>(part)]);
            state.Field("CurrentTime", actor.CurrentTime[static_cast<MCMechPart>(part)]);
            state.Field("LastFrame", actor.LastFrame[static_cast<MCMechPart>(part)]);
        }

        state.Field("JumpVelocity", actor.JumpVelocity);
        state.Field("InJump", actor.InJump);
        state.Field("JumpGoal", actor.JumpGoal);
        state.Field("JumpDirection", actor.JumpDirection);
        state.Field("JumpSetup", actor.JumpSetup);
        state.Field("JumpSpeed", actor.JumpSpeed);
        state.Field("Airborne", actor.Airborne);
        state.Field("LiftOffFrame", actor.LiftOffFrame);
        state.Field("TouchDownFrame", actor.TouchDownFrame);
        state.Field("StopCountdown", actor.StopCountdown);
    }

    void ReadUnit(MCStateReader& state, MCMover& unit)
    {
        ReadBigObject(state, unit);
        state.Field("Velocity", unit.Velocity);
        state.Field("Frame", unit.Frame);
        state.Field("LastValidPosition", unit.LastValidPosition);
        state.Field("TotalDamageTaken", unit.TotalDamageTaken);
        state.Field("WeaponEffectiveness", unit.WeaponEffectiveness);
        state.Field("OptimalRange", unit.OptimalRange);
        state.Field("EngineBlowTime", unit.EngineBlowTime);
        state.Field("PilotingCheckPending", unit.PilotingCheckPending);
        state.Field("PilotCheckModifier", unit.PilotCheckModifier);
        state.Field("DeathTimer", unit.DeathTimer);
        state.Field("DeathExplosionDone", unit.DeathExplosionDone);
        state.Field("Withdrawing", unit.Withdrawing);
        state.Field("PivotDirection", unit.PivotDirection);
        state.Field("DistanceSinceMarkSeen", unit.DistanceSinceMarkSeen);
        state.Field("PathLockLevel", unit.PathLockLevel);
        state.Field("CrashYieldTime", unit.CrashYieldTime);
        state.Field("StationaryTime", unit.StationaryTime);
        state.Field("SalvageRoll", unit.SalvageRoll);
        state.Link("Challenger", unit.Challenger);
        state.Link("RefitBuddy", unit.RefitBuddy);

        for (const MCBodyLocation& location : unit.Body)
        {
            state.Field("Body.CurInternalStructure", location.CurInternalStructure);
            state.Field("Body.DamageState", location.DamageState);
        }

        for (const MCArmorLocation& location : unit.Armor)
        {
            state.Field("Armor.CurArmor", location.CurArmor);
        }

        for (const MCInventoryItem& item : unit.Inventory)
        {
            state.Field("Inventory.Health", item.Health);
            state.Field("Inventory.Disabled", item.Disabled);
            state.Field("Inventory.Amount", item.Amount);
            state.Field("Inventory.ReadyTime", item.ReadyTime);
        }

        if (unit.ObjectClass == MCObjectClass::BattleMech)
        {
            const auto& mech = static_cast<const MCBattleMech&>(unit);
            state.Field("LegStatus", mech.LegStatus);
            state.Field("TorsoStatus", mech.TorsoStatus);
            state.Field("JumpTime", mech.JumpTime);
            state.Field("Mech.InJump", mech.InJump);
            state.Field("Mech.JumpGoal", mech.JumpGoal);
            state.Field("TorsoRotation", mech.TorsoRotation);
            state.Field("RightArmRotation", mech.RightArmRotation);
            state.Field("LeftArmRotation", mech.LeftArmRotation);
            state.Field("LyingDead", mech.LyingDead);
            state.Field("WreckDone", mech.WreckDone);
            ReadLegs(state, static_cast<const MCMechActor&>(*mech.Appearance));
        }
        else if (unit.ObjectClass == MCObjectClass::GroundVehicle)
        {
            const auto& vehicle = static_cast<const MCGroundVehicle&>(unit);
            state.Field("TurretRotation", vehicle.TurretRotation);
            state.Field("WeaponsDeployed", vehicle.WeaponsDeployed);
            state.Field("Refitting", vehicle.Refitting);
            state.Field("SweepTime", vehicle.SweepTime);
            state.Field("MinesToLay", vehicle.MinesToLay);
            state.Field("MineLayTime", vehicle.MineLayTime);
        }
        else if (unit.ObjectClass == MCObjectClass::Elemental)
        {
            const auto& elemental = static_cast<const MCElemental&>(unit);
            state.Field("JumpTime", elemental.JumpTime);
            state.Field("Elemental.InJump", elemental.InJump);
            state.Field("CurHealth", elemental.CurHealth);
            state.Field("Removed", elemental.Removed);
            state.Link("Transport", elemental.Transport);
        }
    }

    /// <summary>Walks every object of the battle in its lists' order (which is the order they take their turns in).</summary>
    template <typename F> void EachObject(const F& read)
    {
        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> object : *list)
            {
                read(static_cast<MCGameObject&>(*object));
            }
        }
    }

    void ReadUnits(MCStateReader& state)
    {
        for (int32_t partId = MCMover::FirstPartId; partId < MCMover::EndPartId; partId++)
        {
            if (const std::shared_ptr<MCMover> unit = GetMoverFromPartId(partId); unit != nullptr)
            {
                state.On("unit", partId);
                ReadUnit(state, *unit);
            }
        }
    }

    void ReadOrder(MCStateReader& state, const MCTacticalOrder& order)
    {
        state.Field("Order.Id", order.Id);
        state.Field("Order.Time", order.Time);
        state.Field("Order.DelayedTime", order.DelayedTime);
        state.Field("Order.Origin", order.Origin);
        state.Field("Order.Code", order.Code);
        state.Field("Order.Attack.Type", order.AttackParams.Type);
        state.Field("Order.Attack.Method", order.AttackParams.Method);
        state.Field("Order.Attack.Range", order.AttackParams.Range);
        state.Field("Order.Attack.Pursue", order.AttackParams.Pursue);
        state.Link("Order.Target", order.Target);
        state.Field("Order.SelectionIndex", order.SelectionIndex);
        state.Field("Order.Stage", order.Stage);
    }

    /// <summary>A pilot's two paths, read from where they're kept: GetMovePath moves them on.</summary>
    void ReadPath(MCStateReader& state, const MCMovePath& path)
    {
        state.Field("Path.Goal", path.Goal);
        state.Field("Path.Target", path.Target);
        state.Field("Path.NumSteps", path.NumSteps);
        state.Field("Path.CurStep", path.CurStep);
        state.Field("Path.Cost", path.Cost);
        state.Field("Path.Marked", path.Marked);

        for (int32_t step = 0; step < path.NumSteps; step++)
        {
            const MCPathStep& at = path.StepList[static_cast<size_t>(step)];
            state.Field("Path.Step.Destination", at.Destination);
            state.Field("Path.Step.Direction", at.Direction);
        }
    }

    template <typename F> void EachPilot(MCStateReader& state, const F& read)
    {
        for (uint32_t number = 1; number <= Scenario()->NumWarriors(); number++)
        {
            if (const std::shared_ptr<MCMechWarrior> pilot = Scenario()->Warrior(number); pilot != nullptr)
            {
                state.On("pilot", static_cast<int32_t>(number));
                read(*pilot);
            }
        }
    }

    void ReadPilots(MCStateReader& state)
    {
        EachPilot(state,
                  [&state](MCMechWarrior& pilot)
                  {
                      state.Field("Status", pilot.Status);
                      state.Field("Wounds", pilot.Wounds);
                      state.Field("OrderState", pilot.OrderState);
                      ReadOrder(state, pilot.CurTacOrder);
                      ReadOrder(state, pilot.LastTacOrder);
                      state.Field("QueuedOrders", pilot.QueuedOrders.Size());
                      state.Field("NextTacOrderId", pilot.NextTacOrderId);
                      state.Link("LastTarget", pilot.LastTarget);
                      state.Field("LastTargetTime", pilot.LastTargetTime);
                      state.Field("LastTargetConserveAmmo", pilot.LastTargetConserveAmmo);
                      state.Link("Attack.Target", pilot.AttackOrders.Target);
                      state.Field("Attack.TargetTime", pilot.AttackOrders.TargetTime);
                      state.Field("BrainUpdateTime", pilot.BrainUpdateTime);
                      state.Field("CombatUpdateTime", pilot.CombatUpdateTime);
                      state.Field("MovementUpdateTime", pilot.MovementUpdateTime);
                      state.Field("LastUnderAttackTime", pilot.LastUnderAttackTime);
                      state.Field("LastContactTime", pilot.LastContactTime);

                      for (const MCMemoryCell& cell : pilot.Memory)
                      {
                          state.Field("Memory", cell.Integer);
                      }

                      for (const MCPilotAlarm& alarm : pilot.Alarm)
                      {
                          state.Field("Alarm.NumTriggers", alarm.NumTriggers);
                      }

                      for (const MCAttackerRec& attacker : pilot.Attackers)
                      {
                          state.Field("Attacker", attacker.AttackerId);
                          state.Field("Attacker.LastTime", attacker.LastTime);
                      }

                      for (const float points : pilot.SkillPoints)
                      {
                          state.Field("SkillPoints", points);
                      }

                      for (const auto& killed : pilot.NumKilled)
                      {
                          state.Field("NumKilled", killed[0]);
                          state.Field("NumKilled", killed[1]);
                      }
                  });
    }

    void ReadMovement(MCStateReader& state)
    {
        EachPilot(state,
                  [&state](MCMechWarrior& pilot)
                  {
                      const MCMoveOrders& orders = pilot.MoveOrders;
                      state.Field("Move.Time", orders.Time);
                      state.Field("Move.SpeedState", orders.SpeedState);
                      state.Field("Move.SpeedThrottle", orders.SpeedThrottle);
                      state.Field("Move.GoalType", orders.GoalType);
                      state.Field("Move.GoalLocation", orders.GoalLocation);
                      state.Link("Move.GoalObject", orders.GoalObject);
                      state.Field("Move.NextUpdate", orders.NextUpdate);
                      state.Field("Move.CurWayPt", orders.CurWayPt);
                      state.Field("Move.NumGlobalSteps", orders.NumGlobalSteps);
                      state.Field("Move.CurGlobalStep", orders.CurGlobalStep);
                      state.Field("Move.TimeOfLastStep", orders.TimeOfLastStep);
                      state.Field("Move.MoveState", orders.MoveState);
                      state.Field("Move.MoveStateGoal", orders.MoveStateGoal);
                      state.Field("Move.YieldTime", orders.YieldTime);
                      state.Field("Move.YieldState", orders.YieldState);
                      state.Field("Move.Run", orders.Run);

                      for (const std::unique_ptr<MCMovePath>& path : orders.Path)
                      {
                          if (path != nullptr)
                          {
                              ReadPath(state, *path);
                          }
                      }
                  });

        int32_t place = 0;

        for (const std::shared_ptr<MCPathQueueRec>& asked : PathManager().Queue())
        {
            state.On("path asked", place++);
            const std::shared_ptr<MCMechWarrior> pilot = asked->Pilot.lock();
            state.Field("Pilot", pilot != nullptr ? pilot->Index : -1);
            state.Field("Priority", asked->Priority);
            state.Field("MoveParams", asked->MoveParams);
            state.Field("InitPath", asked->InitPath);
        }
    }

    /// <summary>The number a terrain object's listing names it by: its block and vertex.</summary>
    template <typename T> int32_t PlaceOf(const T& object)
    {
        constexpr int32_t VerticesBlock = 1000;
        return object.BlockNumber * VerticesBlock + object.VertexNumber;
    }

    void ReadStructures(MCStateReader& state)
    {
        EachObject(
            [&state](MCGameObject& object)
            {
                switch (object.ObjectClass)
                {
                    case MCObjectClass::Building:
                    {
                        auto& building = static_cast<MCBuilding&>(object);
                        state.On("building", PlaceOf(building));
                        ReadBigObject(state, building);
                        state.Field("Burning", building.Burning);
                        state.Field("OnFire", building.FireObject != nullptr);
                        state.Field("BurnTime", building.BurnTime);
                        state.Field("TileNum", building.TileNum);
                        state.Field("CommanderId", building.CommanderId);
                        break;
                    }
                    case MCObjectClass::TreeBuilding:
                    {
                        auto& building = static_cast<MCTreeBuilding&>(object);
                        state.On("tree building", PlaceOf(building));
                        ReadBigObject(state, building);
                        state.Field("Burning", building.Burning);
                        state.Field("OnFire", building.FireObject != nullptr);
                        state.Field("BurnTime", building.BurnTime);
                        state.Field("Collapsing", building.Collapsing);
                        state.Field("Collapsed", building.Collapsed);
                        state.Field("CommanderId", building.CommanderId);
                        state.Field("Looks", building.Appearance->CurrentState);

                        if (building.Collapsing)
                        {
                            state.Field("CollapseFrame", building.Appearance->CurrentFrame);
                        }
                        break;
                    }
                    case MCObjectClass::Tree:
                    {
                        auto& tree = static_cast<MCTree&>(object);
                        state.On("tree", PlaceOf(tree));
                        ReadBigObject(state, tree);
                        state.Field("FireStarted", tree.FireStarted);
                        state.Field("OnFire", tree.FireObject != nullptr);
                        state.Field("Falling", tree.Falling);
                        state.Field("Fallen", tree.Fallen);
                        state.Field("Burnt", tree.Burnt);
                        state.Field("Looks", tree.Appearance->CurrentState);

                        if (tree.Falling)
                        {
                            state.Field("FallFrame", tree.Appearance->CurrentFrame);
                        }
                        break;
                    }
                    case MCObjectClass::MiscTerrainObject:
                    {
                        auto& misc = static_cast<MCMiscTerrainObject&>(object);
                        state.On("wall, bridge or forest", PlaceOf(misc));
                        ReadObject(state, misc);
                        state.Field("Damage", misc.Damage);
                        state.Field("Destroyed", misc.Destroyed);
                        state.Field("OverlayDestroyed", misc.OverlayDestroyed);
                        state.Field("OnFire", misc.FireObject != nullptr);
                        break;
                    }
                    case MCObjectClass::Gate:
                    {
                        auto& gate = static_cast<MCGate&>(object);
                        state.On("gate", PlaceOf(gate));
                        ReadBigObject(state, gate);
                        state.Field("Destroyed", gate.Destroyed);
                        state.Field("BlownOpen", gate.BlownOpen);
                        state.Field("LockedClosed", gate.LockedClosed);
                        state.Field("OpenRequested", gate.OpenRequested);
                        state.Field("IsOpen", gate.IsOpen);
                        state.Field("IsOpening", gate.IsOpening);
                        state.Field("IsClosed", gate.IsClosed);
                        state.Field("IsClosing", gate.IsClosing);
                        state.Field("Destroying", gate.Destroying);
                        state.Field("Looks", gate.Appearance->CurrentState);
                        state.Field("OpeningFrame", gate.Appearance->CurrentFrame);
                        break;
                    }
                    case MCObjectClass::Turret:
                    {
                        auto& turret = static_cast<MCTurret&>(object);
                        state.On("turret", PlaceOf(turret));
                        ReadBigObject(state, turret);
                        state.Field("Destroyed", turret.Destroyed);
                        state.Field("TurretRotation", turret.TurretRotation);
                        state.Field("WeaponDeployed", turret.WeaponDeployed);
                        state.Field("ReadyTime", turret.ReadyTime);
                        state.Link("Target", turret.Target);

                        if (turret.FixedTurret == 0)
                        {
                            const auto& popUp = static_cast<MCPUAppearance&>(*turret.Appearance);
                            state.Field("Looks", popUp.CurrentState);
                            state.Field("RisingFrame", popUp.CurrentFrame);
                        }
                        break;
                    }
                    case MCObjectClass::TrainCar:
                    {
                        auto& car = static_cast<MCTrainCar&>(object);
                        state.On("train car", static_cast<int32_t>(car.PartId));
                        ReadBigObject(state, car);
                        state.Field("Speed", car.Speed);
                        state.Field("Derailed", car.Derailed);
                        state.Field("Wrecked", car.Wrecked);
                        break;
                    }
                    default:
                    {
                        break;
                    }
                }
            });
    }

    void ReadMap(MCStateReader& state)
    {
        const MCScenarioMap& map = GameMap();
        state.On("map", 0);

        for (int32_t row = 0; row < map.Height; row++)
        {
            const std::span<const MCMapTile> tiles(&map.Map[static_cast<size_t>(row) * static_cast<size_t>(map.Width)],
                                                   static_cast<size_t>(map.Width));
            state.Bytes("Row", {reinterpret_cast<const uint8_t*>(tiles.data()), tiles.size_bytes()});
        }

        const MCGlobalMap& doors = GlobalMoveMap();

        for (const MCGlobalMapArea& area : doors.Areas)
        {
            state.Field("Area.Open", area.Open);
            state.Field("Area.Closed", area.Closed);
        }

        for (const MCGlobalMapDoor& door : doors.Doors)
        {
            state.Field("Door.Open", door.Open);
        }

        state.Bytes("PathCostTable", doors.PathCostTable);

        // What the ground shows broken, and the ground off the map's edge, which the first turn raises.
        for (int32_t block = 0; block <= MCTerrain::TotalBlocks; block++)
        {
            for (int32_t vertex = 0; vertex < MCTerrain::VerticesBlockSide * MCTerrain::VerticesBlockSide; vertex++)
            {
                const MCPrecompVertex& ground = Terrain()->MapBlocks->Block(block)[static_cast<size_t>(vertex)];
                state.Field("Ground.Overlay", ground.OverlayData);
                state.Field("Ground.Elevation", ground.Elevation);
            }
        }

        for (const auto& [name, seen] : {std::pair("Seen by the Inner Sphere", Terrain()->ISVisibleBits.get()),
                                         std::pair("Seen by the clan", Terrain()->ClanVisibleBits.get()),
                                         std::pair("Seen by the Renegades", Terrain()->RenegadesVisibleBits.get())})
        {
            if (seen != nullptr)
            {
                state.Bytes(name, seen->Data());
            }
        }
    }

    void ReadScripts(MCStateReader& state)
    {
        state.On("script", 0);
        state.Field("ScenarioResult", ScenarioResult);

        if (Scenario()->ScenarioBrain != nullptr)
        {
            state.Field("ReturnValue", Scenario()->ScenarioBrain->ReturnValue());
        }

        if (const std::shared_ptr<MCAblRuntime> abl = AblRuntime(); abl != nullptr)
        {
            state.Field("MissionMessageCode", abl->MissionMessageCode);
            state.Field("MissionMessageParam", abl->MissionMessageParam);

            for (const MCAblMissionScriptMessage& message : abl->MissionScriptMessages)
            {
                state.Field("Message.Code", message.Code);
                state.Field("Message.Param", message.Param);
            }

            // By number: one gone leaves the last in its place, so their order is the history's, and nothing goes by it.
            std::vector<std::shared_ptr<MCAblModule>> modules = abl->Instances();
            std::erase(modules, nullptr);
            std::ranges::sort(modules, {}, [](const std::shared_ptr<MCAblModule>& module) { return module->Id(); });

            for (const std::shared_ptr<MCAblModule>& module : modules)
            {
                state.On("module", module->Id());
                state.Field("ReturnValue", module->ReturnValue());
            }
        }
    }

    void ReadMission(MCStateReader& state)
    {
        state.On("mission", 0);
        state.Field("Turn", Turn);
        state.Field("ScenarioTime", ScenarioTime);
        state.Field("ActualTime", ActualTime);
        state.Field("TimeLimit", Scenario()->TimeLimit);
        state.Field("StartUpCountdown", Scenario()->StartUpCountdown);

        for (int32_t i = 0; i < Scenario()->Objectives.Count(); i++)
        {
            state.Field("Objective.Status", Scenario()->Objectives[i].Status);
            state.Field("Objective.Type", Scenario()->Objectives[i].Type);
            state.Fields("Objective.Position", Scenario()->Objectives[i].Position);
            state.Field("Objective.TimeLeft", Scenario()->CheckObjectiveTimer(i));
        }

        MCGuiTimerManager& timers = *GuiSystem().TimerManager;

        for (int32_t i = 0; i < timers.NumTimers(); i++)
        {
            if (const std::shared_ptr<MCGuiTimer> timer = timers.GetTimer(i);
                timer != nullptr && timer->EventType == MCScriptTimerEvent)
            {
                state.On("script timer", timer->EventData);
                state.Field("TimeLeft",
                            static_cast<int32_t>(timer->LastTime + timer->Interval - MCPort::Milliseconds()));
            }
        }
    }

    void ReadSensors(MCStateReader& state)
    {
        for (int32_t id = 0; id < MCForces::NumTeams; id++)
        {
            const std::shared_ptr<MCTeam> team = Forces().Team(id);

            if (team == nullptr)
            {
                continue;
            }

            state.On("team", id);
            state.Field("NextSensorUpdate", team->NextSensorUpdate);
            state.Field("NumEnemyContacts", team->NumEnemyContacts);

            for (const uint16_t contact : team->LosContacts())
            {
                state.Field("LosContact", contact);
            }

            for (const std::weak_ptr<MCSensorSystem>& held : team->Sensors())
            {
                if (const std::shared_ptr<MCSensorSystem> sensor = held.lock(); sensor != nullptr)
                {
                    state.Field("Sensor.Id", sensor->Id);
                    state.Link("Sensor.Owner", sensor->Owner);
                    state.Field("Sensor.Range", sensor->Range);
                    state.Field("Sensor.CurrentRange", sensor->CurrentRange);
                    state.Field("Sensor.RangeChangeTurn", sensor->RangeChangeTurn);
                    state.Field("Sensor.NextScanTime", sensor->NextScanTime);
                    state.Field("Sensor.TotalContacts", sensor->TotalContacts);
                }
            }
        }
    }

    void ReadInFlight(MCStateReader& state)
    {
        int32_t place = 0;
        EachObject(
            [&state, &place](MCGameObject& object)
            {
                switch (object.ObjectClass)
                {
                    case MCObjectClass::Laser:
                    {
                        auto& laser = static_cast<MCLaser&>(object);
                        state.On("laser", place++);
                        ReadBigObject(state, laser);
                        state.Field("CurrentStage", laser.CurrentStage);
                        state.Field("StageTimeLeft", laser.StageTimeLeft);
                        state.Field("PpcFrame", laser.PpcFrame);
                        state.Field("PpcFrameTimeLeft", laser.PpcFrameTimeLeft);
                        state.Field("HitEffectCreated", laser.HitEffectCreated);
                        state.Field("DamageApplied", laser.DamageApplied);
                        state.Link("Target", laser.Target);
                        break;
                    }
                    case MCObjectClass::Bullet:
                    {
                        auto& bullet = static_cast<MCBullet&>(object);
                        state.On("bullet", place++);
                        ReadBigObject(state, bullet);
                        state.Field("BulletPosition", bullet.BulletPosition);
                        state.Field("ClosestDistanceSq", bullet.ClosestDistanceSq);
                        state.Link("Target", bullet.Target);
                        break;
                    }
                    case MCObjectClass::ProjectileLaser:
                    {
                        auto& bolt = static_cast<MCProjectileLaser&>(object);
                        state.On("bolt", place++);
                        ReadBigObject(state, bolt);
                        state.Field("HeadPosition", bolt.HeadPosition);
                        state.Field("ClosestDistanceSq", bolt.ClosestDistanceSq);
                        state.Link("Target", bolt.Target);
                        break;
                    }
                    case MCObjectClass::Explosion:
                    {
                        auto& explosion = static_cast<MCExplosion&>(object);
                        state.On("explosion", place++);
                        ReadBigObject(state, explosion);
                        state.Field("TimeAlive", explosion.TimeAlive);
                        state.Field("CollisionChecked", explosion.CollisionChecked);
                        break;
                    }
                    case MCObjectClass::Artillery:
                    {
                        auto& strike = static_cast<MCArtillery&>(object);
                        state.On("strike", place++);
                        ReadBigObject(state, strike);
                        state.Field("JustCreated", strike.JustCreated);
                        state.Field("TimeToImpact", strike.TimeToImpact);
                        state.Field("TimeToLaunch", strike.TimeToLaunch);
                        state.Field("SensorRange", strike.SensorRange);
                        state.Field("SensorTime", strike.SensorTime);
                        state.Field("HasImpacted", strike.HasImpacted);
                        state.Field("SensorActive", strike.SensorActive);
                        break;
                    }
                    case MCObjectClass::CameraDrone:
                    {
                        auto& drone = static_cast<MCCameraDrone&>(object);
                        state.On("drone", place++);
                        ReadBigObject(state, drone);
                        state.Field("LaunchTime", drone.LaunchTime);
                        state.Field("TargetTileRow", drone.TargetTileRow);
                        state.Field("TargetTileCol", drone.TargetTileCol);
                        break;
                    }
                    case MCObjectClass::Fire:
                    {
                        auto& fire = static_cast<MCFire&>(object);
                        state.On("fire", place++);
                        ReadBigObject(state, fire);
                        state.Field("ExtentRadius", fire.ExtentRadius);
                        state.Field("BurningOut", fire.BurningOut);
                        state.Link("BurningObject", fire.BurningObject);

                        for (const MCFireFlame& flame : fire.Flames)
                        {
                            state.Field("Flame.StartDelay", flame.StartDelay);
                            state.Field("Flame.LoopsLeft", flame.LoopsLeft);
                            state.Field("Flame.TimeLeftToBurn", flame.TimeLeftToBurn);
                        }
                        break;
                    }
                    default:
                    {
                        break;
                    }
                }
            });
    }

    void Read(MCStateReader& state, MCStatePart part)
    {
        if (Scenario() == nullptr || ObjectList() == nullptr)
        {
            return;
        }

        switch (part)
        {
            case MCStatePart::Units:
                ReadUnits(state);
                break;
            case MCStatePart::Pilots:
                ReadPilots(state);
                break;
            case MCStatePart::Movement:
                ReadMovement(state);
                break;
            case MCStatePart::Structures:
                ReadStructures(state);
                break;
            case MCStatePart::Map:
                ReadMap(state);
                break;
            case MCStatePart::Scripts:
                ReadScripts(state);
                break;
            case MCStatePart::Mission:
                ReadMission(state);
                break;
            case MCStatePart::Sensors:
                ReadSensors(state);
                break;
            case MCStatePart::InFlight:
                ReadInFlight(state);
                break;
            case MCStatePart::Dice:
            {
                state.On("dice", 0);
                state.Field("State", MCPort::RandState());
                break;
            }
        }
    }
}

MCTestGame::MCPartHashes MCTestGame::PartHashes()
{
    MCPartHashes hashes{};

    for (size_t part = 0; part < StatePartCount; part++)
    {
        MCStateReader state(false);
        Read(state, static_cast<MCStatePart>(part));
        hashes[part] = state.Hash();
    }

    return hashes;
}

std::string MCTestGame::PartListing(MCStatePart part)
{
    MCStateReader state(true);
    Read(state, part);
    return state.Listing();
}

uint32_t MCTestGame::WholeHash(std::initializer_list<uint32_t> hashes)
{
    uint32_t hash = FnvStart;

    for (const uint32_t part : hashes)
    {
        hash = (hash ^ part) * FnvPrime;
    }

    return hash;
}
