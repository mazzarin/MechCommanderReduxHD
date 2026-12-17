#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-save.md, "What it holds"): every field of the classes a battle is
// made of, each named once and marked saved, rebuilt or not needed, with why. A field that isn't named fails the tests
// (MissionSaveFieldTests.cpp), which have the compiler's own list of each class's fields.

class MCSaveArchive;

/// <summary>Every class with a routine, and how it is declared: X(class or struct, name).</summary>
#define MC_SAVE_CLASSES(X)               \
    X(class, MCCamera)                   \
    X(struct, MCForceUnit)               \
    X(class, MCSalvageList)              \
    X(class, MCMinimap)                  \
    X(class, MCBattleModel)              \
    X(class, MCCommandParser)            \
    X(class, MCTacticalInterface)        \
    X(class, MCBaseObject)               \
    X(class, MCGameObject)               \
    X(class, MCBigGameObject)            \
    X(class, MCMover)                    \
    X(class, MCBattleMech)               \
    X(class, MCGroundVehicle)            \
    X(class, MCElemental)                \
    X(struct, MCBodyLocation)            \
    X(struct, MCCriticalSpace)           \
    X(struct, MCArmorLocation)           \
    X(struct, MCInventoryItem)           \
    X(struct, MCAmmoTally)               \
    X(struct, MCPathRangeLock)           \
    X(class, MCControl)                  \
    X(class, MCMechAIControl)            \
    X(class, MCGroundVehicleAIControl)   \
    X(class, MCElementalAIControl)       \
    X(class, MCPlayerControl)            \
    X(class, MCControlData)              \
    X(class, MCMechControlData)          \
    X(class, MCGroundVehicleControlData) \
    X(class, MCElementalControlData)     \
    X(class, MCDynamics)                 \
    X(class, MCMechDynamics)             \
    X(class, MCGroundVehicleDynamics)    \
    X(class, MCElementalDynamics)        \
    X(struct, MCSalvageItem)             \
    X(struct, MCWeaponShotInfo)          \
    X(class, MCAppearance)               \
    X(class, MCMechActor)                \
    X(class, MCGVAppearance)             \
    X(class, MCElementalActor)           \
    X(class, MCPUAppearance)             \
    X(class, MCVfxAppearance)            \
    X(class, MCVfxBuildingAppearance)    \
    X(class, MCArmAppearance)            \
    X(struct, MCOpeningAsked)            \
    X(struct, MCDrawnFacing)             \
    X(struct, MCDrawnStride)             \
    X(struct, MCDrawnArm)                \
    X(class, MCMechWarrior)              \
    X(struct, MCAttackerRec)             \
    X(struct, MCPilotAlarm)              \
    X(class, MCTacticalOrder)            \
    X(struct, MCQueuedTacOrder)          \
    X(class, MCTacOrderQueue)            \
    X(struct, MCMoveOrders)              \
    X(class, MCMovePath)                 \
    X(struct, MCPathStep)                \
    X(struct, MCAttackOrders)            \
    X(struct, MCPathQueueRec)            \
    X(class, MCTeam)                     \
    X(class, MCCommander)                \
    X(class, MCMoverGroup)               \
    X(class, MCSensorSystem)             \
    X(struct, MCSystemTracker)           \
    X(struct, MCPotentialContact)        \
    X(union, MCMemoryCell)               \
    X(struct, MCWayPath)                 \
    X(struct, MCTacOrderMoveParams)      \
    X(struct, MCTacOrderAttackParams)    \
    X(struct, MCGlobalPathStep)          \
    X(class, MCBuilding)                 \
    X(class, MCTreeBuilding)             \
    X(class, MCTree)                     \
    X(class, MCMiscTerrainObject)        \
    X(class, MCTerrainObject)            \
    X(class, MCGate)                     \
    X(class, MCTurret)                   \
    X(class, MCTrainCar)                 \
    X(class, MCTrain)                    \
    X(class, MCFireLink)                 \
    X(class, MCLaser)                    \
    X(class, MCBullet)                   \
    X(class, MCProjectileLaser)          \
    X(class, MCExplosion)                \
    X(class, MCArtillery)                \
    X(class, MCCameraDrone)              \
    X(class, MCFire)                     \
    X(struct, MCFireFlame)               \
    X(struct, MCScenarioObjective)       \
    X(class, MCObjectiveList)            \
    X(struct, MCPart)                    \
    X(struct, MCCreatedPart)             \
    X(class, MCScenario)                 \
    X(class, MCScenarioMap)              \
    X(struct, MCPreservedTile)           \
    X(class, MCGlobalMap)                \
    X(struct, MCGlobalMapArea)           \
    X(struct, MCGlobalMapDoor)           \
    X(class, MCAblRuntime)               \
    X(class, MCAblModule)                \
    X(struct, MCAblMissionScriptMessage) \
    X(class, MCTerrain)                  \
    X(class, MCEffectSystem)             \
    X(class, MCCraterManager)            \
    X(struct, MCCraterData)              \
    X(class, MCSensorSystemManager)      \
    X(class, MCPotentialContactManager)  \
    X(class, MCTrainManager)             \
    X(class, MCObjectMap)                \
    X(struct, MCObjectPosition)          \
    X(class, MCObjectQueue)              \
    X(class, MCObjectList)               \
    X(class, MCObjectSystem)             \
    X(class, MCMovePathManager)          \
    X(class, MCBrainSchedule)            \
    X(class, MCForces)

#define MC_SAVE_DECLARED(kind, name) kind name;
MC_SAVE_CLASSES(MC_SAVE_DECLARED)
#undef MC_SAVE_DECLARED

enum class MCObjectClass : int32_t;

/// <summary>What the save does with an object, by its class.</summary>
enum class MCObjectKeeping
{
    /// <summary>Saved with its class's own fields.</summary>
    Own,
    /// <summary>Saved as a game object: the class has no fields past those.</summary>
    Plain,
    /// <summary>An effect, not saved: it starts again (SPEC-mission-save.md, "What it holds").</summary>
    StartsAgain,
};

/// <summary>
/// A routine a class: its base's fields first, then its own. The same routine writes the fields, reads them back and
/// tells what it names (MCSaveArchive). A friend of the classes that keep theirs private.
/// </summary>
struct MCSaveFields
{
#define MC_SAVE_FIELDS(kind, name) static void Fields(MCSaveArchive& a, name& o);
    MC_SAVE_CLASSES(MC_SAVE_FIELDS)
#undef MC_SAVE_FIELDS

    /// <summary>An object's fields, as the class it is: each class with fields of its own has its case here.</summary>
    static void Object(MCSaveArchive& a, MCBaseObject& object);
    /// <summary>
    /// What the save does with objects of a class. None for one no battle had when the save was written: a class added
    /// later fails the tests until it's said here, and has its case in <see cref="Object"/> if it keeps fields.
    /// </summary>
    static std::optional<MCObjectKeeping> KindOf(MCObjectClass objectClass);
    /// <summary>The scripts' sections: what each remembers, and their timers.</summary>
    static void Scripts(MCSaveArchive& a);
    static void Script(MCSaveArchive& a, MCAblModule& module);
    static void Timers(MCSaveArchive& a);
    /// <summary>Who holds which cell of the map ahead of it, and which cells are claimed to stop on.</summary>
    static void Reservations(MCSaveArchive& a);
    /// <summary>The part numbers' holders, the next object's number, whose turn's end is to come, and the dice.</summary>
    static void Numbers(MCSaveArchive& a);

    /// <summary>
    /// What the player has before them: the camera, the selection, the deck's pages, the minimap, the salvage listed and
    /// the music. Read once the battlefield is up, whose start sets them anew.
    /// </summary>
    static void View(MCSaveArchive& a);

    /// <summary>
    /// Once a battle is read: the numbers one part of it looks another up by, each with something there. One that has
    /// nothing is the save's error, as is a contact in a list that isn't its own.
    /// </summary>
    static void Check(MCSaveArchive& a);
    /// <summary>The same for one object of the battle: what it can't be without, and its places in its own lists.</summary>
    static void Check(MCSaveArchive& a, MCBaseObject& object);
    /// <summary>
    /// After a read that was refused: the sides', sensors' and contacts' numbers for each other taken out, so that the
    /// mission's end, which takes each object off them, looks nothing up by one that's wrong.
    /// </summary>
    static void Sever();

    // What the pools and lists keep private, for the save's references.
    static std::shared_ptr<MCSensorSystem> Sensor(int32_t id);
    static std::shared_ptr<MCPotentialContact> Contact(int32_t id);
    static const std::vector<std::shared_ptr<MCTrain>>& Trains();
    /// <summary>A fire its object still holds, lit and not burning yet.</summary>
    static std::shared_ptr<MCFire> HeldFire(const MCFireLink& link);
};
