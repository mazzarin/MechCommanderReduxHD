#include "stdafx.h"
#include "abl/MCAblEffects.h"
#include "abl/MCAblCoopLedger.h"
#include "abl/MCAblRoutineList.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFatal.h"
#include "main/MCGameStrings.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCCoopIds.h"
#include "mission/MCEarthquake.h"
#include "mission/MCEventsScript.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCArtillery.h"
#include "object/MCBuilding.h"
#include "object/MCForces.h"
#include "object/MCGate.h"
#include "object/MCGroundVehicle.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCTrain.h"
#include "object/MCTrainCar.h"
#include "object/MCTreeBuilding.h"
#include "object/MCTurret.h"
#include "sound/MCSoundSystem.h"
#include "sprite/MCVfxBuildingAppearance.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <ranges>

namespace
{
    using Key = MCAblRoutineKey;

    /// <summary>A routine whose effect is made here, and the numbers it carries.</summary>
    struct MCShapedRoutine
    {
        Key Routine;
        MCAblEffectShape Shape;
    };

    // Port-only (Redux HD): an objective's timer carries its seconds and the host's scenario time it started at, so a
    // guest's counts down to the host's deadline, not from when the effect arrives.
    constexpr MCShapedRoutine Shapes[] = {{Key::SetObjectiveTimer, {.Integers = 1, .Reals = 2}}, // objective; seconds
                                          {Key::SetObjectiveStatus, {.Integers = 2}},            // objective, status
                                          {Key::SetObjectiveType, {.Integers = 2}},              // objective, kind
                                          {Key::SetObjectivePos, {.Integers = 1, .Reals = 3}},   // objective; x, y, z
                                          {Key::PlayDigitalMusic, {.Integers = 1}},              // music
                                          {Key::StopMusic, {}},                                  //
                                          {Key::PlaySoundEffect, {.Integers = 1}},               // sound
                                          {Key::PlayVideo, {.Integers = 1}},                     // video
                                          {Key::PlayBetty, {.Integers = 1}},                     // Betty's line
                                          {Key::ObjectChangeSides, {.Integers = 2}},             // object, alignment
                                          {Key::SetCaptured, {.Integers = 1}},                   // object
                                          {Key::SetCaptureable, {.Integers = 2}},                // object, capturable
                                          {Key::SetPotentialContact, {.Integers = 2}}, // object or group, contact kind
                                          {Key::SetObjectActive, {.Integers = 2}},     // object or group, active
                                          {Key::ObjectCreate, {.Integers = 1}},        // the mission's part
                                          {Key::SetRevealed, {.Integers = 1, .Reals = 3}},   // team; radius, x, y
                                          {Key::SetSalvage, {.Integers = 3}},                // object, item, count
                                          {Key::SetSalvageStatus, {.Integers = 2}},          // object, status
                                          {Key::LockGateOpen, {.Integers = 1}},              // gate
                                          {Key::LockGateClosed, {.Integers = 1}},            // gate
                                          {Key::ReleaseGateLock, {.Integers = 1}},           // gate
                                          {Key::SetAnimation, {.Integers = 3}},              // object, state, substate
                                          {Key::SetBuildingName, {.Integers = 2}},           // building, string
                                          {Key::SetTrainSpeed, {.Integers = 1, .Reals = 1}}, // train car; speed
                                          {Key::PlaySpeech, {.Integers = 2}},                // speaker's unit, line
                                          {Key::SetStrikes, {.Integers = 3}},                // commander, kind, count
                                          {Key::AddStrikes, {.Integers = 3}},                // commander, kind, more
                                          {Key::CallStrikeEx, {.Integers = 1, .Reals = 4}}}; // the map's: Disaster

    /// <summary>An objective timer's seconds as the GUI's timers count them.</summary>
    constexpr float MillisecondsASecond = 1000.0f;

    /// <summary>The effects a co-op host's game has made and not yet sent.</summary>
    std::vector<MCAblEffect> Kept;

    /// <summary>Whether this game keeps the effects it makes for guests: a co-op mission's host's, its script's own.</summary>
    bool KeepsEffects()
    {
        return MCCoopIds::InForce() && MultiPlayer() != nullptr && MultiPlayer()->IsServer != 0;
    }

    /// <summary>
    /// Keeps <paramref name="effect"/>, one of this turn's, for the guests. What a script says again every turn (X3-1's
    /// alarm: 21 turrets brought in, the ground round each shown) goes once a batch: a fast host's 80 turns' worth is
    /// 94 messages, and a guest with 128 unanswered is dropped.
    /// </summary>
    void KeepForGuests(const MCAblEffect& effect)
    {
        switch (effect.Routine)
        {
            case Key::SetObjectActive:
            {
                // One waiting stands, until what it names (a group may hold any unit) is set the other way or a unit is
                // made. X3-1 sets others the other way every turn too, once its roadblock's power is out.
                const int32_t part = effect.Integers.front();

                for (const MCAblEffect& kept : std::views::reverse(Kept))
                {
                    if (kept == effect)
                    {
                        return;
                    }

                    if (kept.Routine == Key::ObjectCreate ||
                        (kept.Routine == effect.Routine && kept.Integers.back() != effect.Integers.back() &&
                         (kept.Integers.front() == part || IsGroupId(kept.Integers.front()) || IsGroupId(part))))
                    {
                        break;
                    }
                }

                break;
            }
            case Key::ObjectCreate:
            {
                // A unit is made once; X3-1 asks for its own every turn for ten seconds.
                if (std::ranges::contains(Kept, effect))
                {
                    return;
                }

                break;
            }
            case Key::SetRevealed:
                // The ground shown again, last: it shows what came between too.
                std::erase(Kept, effect);
                break;
            case Key::SetObjectivePos:
                // An objective is where it was last put.
                std::erase_if(Kept, [&effect](const MCAblEffect& kept)
                              { return kept.Routine == effect.Routine && kept.Integers == effect.Integers; });
                break;
            default:
                break;
        }

        Kept.push_back(effect);
    }

    /// <summary>The object the script names <paramref name="partId"/> (ScriptObject).</summary>
    std::shared_ptr<MCGameObject> GameObject(int32_t partId)
    {
        return std::static_pointer_cast<MCGameObject>(ScriptObject(partId));
    }

    int32_t ChangeSides(int32_t partId, int32_t alignment)
    {
        if (const std::shared_ptr<MCGameObject> object = GameObject(partId);
            object != nullptr && object->GetObjectType() != nullptr)
        {
            object->SetAlignment(alignment);
        }

        return 0;
    }

    int32_t SetCaptured(int32_t partId)
    {
        if (const std::shared_ptr<MCGameObject> object = GameObject(partId); object != nullptr)
        {
            object->SetCaptured();
        }

        return 0;
    }

    int32_t SetCaptureable(int32_t partId, int32_t given)
    {
        const int32_t captureable = given == 1 ? 1 : 0;
        const std::shared_ptr<MCGameObject> object = GameObject(partId);

        if (object == nullptr)
        {
            return 0;
        }

        // A match's buildings can be captured back (1998's multiplayer); co-op's are single player's, a capture kept.
        if (MCCoopIds::MatchInForce())
        {
            object->ClearCaptured();
        }

        switch (object->ObjectClass)
        {
            case MCObjectClass::GroundVehicle:
                static_cast<MCGroundVehicle&>(*object).Captureable = captureable;
                break;
            case MCObjectClass::Building:
                static_cast<MCBuilding&>(*object).Captureable = captureable;
                break;
            case MCObjectClass::TreeBuilding:
                static_cast<MCTreeBuilding&>(*object).Captureable = captureable;
                break;
            case MCObjectClass::Turret:
                // Original behaviour (OB-044): a turret's flag goes where tree buildings keep theirs, +0x110,
                // which is the turret's lastFireTime.
                static_cast<MCTurret&>(*object).LastFireTime = std::bit_cast<float>(captureable);
                break;
            default:
                break;
        }

        return 0;
    }

    int32_t SetPotentialContact(int32_t partId, int32_t contactType)
    {
        if (IsGroupId(partId))
        {
            for (const std::shared_ptr<MCMover>& mover : GetGroupMovers(partId))
            {
                mover->SetPotentialContact(contactType);
            }
        }
        else if (const std::shared_ptr<MCGameObject> object = GameObject(partId); object != nullptr)
        {
            object->SetPotentialContact(contactType);
        }

        // Original behaviour: the contact type is left on the stack as the result.
        return contactType;
    }

    /// <summary>
    /// The script's setActive on <paramref name="object"/>, its card shown. OB-304 (fixed): one brought in starts with
    /// none of the orders its lance was given before: the original's set off for them as it was found.
    /// </summary>
    void SetActiveNow(MCBaseObject& object, int active)
    {
        object.SetAwake(active);

        if (active != 0 && IsMoverClass(object.ObjectClass))
        {
            if (const std::shared_ptr<MCMechWarrior> pilot = static_cast<MCMover&>(object).GetPilot(); pilot != nullptr)
            {
                pilot->DropPlayerOrders();
            }
        }

        TacticalInterface()->ActivateMech(object.PartId);
    }

    int32_t SetActive(int32_t partId, int32_t given)
    {
        const int active = given == 1 ? 1 : 0;
        int32_t numChanged = 0;

        if (!IsGroupId(partId))
        {
            const std::shared_ptr<MCGameObject> object = GameObject(partId);

            if (object && object->GetAwake() != active)
            {
                SetActiveNow(*object, active);
                numChanged = 1;
            }

            return numChanged;
        }

        // Original behaviour: the walk stops at the first member already in the wanted state.
        std::shared_ptr<MCBaseObject> object = MCObjectQueue::FindObjectInGroup(nullptr, partId);

        while (object && static_cast<MCGameObject&>(*object).GetAwake() != active)
        {
            SetActiveNow(*object, active);
            numChanged++;
            object = MCObjectQueue::FindObjectInGroup(object, partId);
        }

        return numChanged;
    }

    int32_t Create(int32_t scriptId)
    {
        // Port-only (Redux HD): in co-op, the mission's number's unit (MCCoopIds), which it answers by.
        const int32_t partId = MCCoopIds::FromScript(scriptId);
        const std::vector<MCCreatedPart>& createdParts = Scenario()->CreatedParts;
        const auto created = std::ranges::find(createdParts, partId, &MCCreatedPart::PartId);

        if (created == createdParts.end() || created->Created)
        {
            return 0;
        }

        Scenario()->CreateScenarioObject(partId);
        InnerSphereTeam()->ScanBattlefield();

        if (AlliedTeam())
        {
            AlliedTeam()->ScanBattlefield();
        }

        return scriptId;
    }

    int32_t Reveal(int32_t teamId, float radius, float x, float y)
    {
        const MCVector3D looker{x, y, 0.0f};
        const MCVector3D lookVector{0.0f, 0.0f, 0.0f};
        Terrain()->MarkRadiusSeen(looker, lookVector, 360.0f, radius, static_cast<uint8_t>(teamId));

        if (teamId == 1)
        {
            InnerSphereTeam()->ScanBattlefield();
        }
        else
        {
            ClanTeam()->ScanBattlefield();
        }

        if (AlliedTeam())
        {
            AlliedTeam()->ScanBattlefield();
        }

        return 0;
    }

    int32_t AddSalvage(int32_t partId, int32_t itemId, int32_t numItems)
    {
        if (IsGroupId(partId))
        {
            return 0;
        }

        const std::shared_ptr<MCGameObject> object = GameObject(partId);

        // An object without a salvage list (not a big object) takes nothing, yet the call still succeeds.
        if (object == nullptr)
        {
            return 0;
        }

        object->AddSalvage(static_cast<uint8_t>(itemId), static_cast<uint8_t>(numItems));
        return 1;
    }

    int32_t SetSalvageStatus(int32_t partId, int32_t status)
    {
        if (IsGroupId(partId))
        {
            return 0;
        }

        const std::shared_ptr<MCGameObject> object = GameObject(partId);

        if (object == nullptr || !BattleOpen() || !(IsMover(*object) || object->IsBuilding()))
        {
            return 0;
        }

        return status == 1 ? TacticalInterface()->AddSalvage(object) : TacticalInterface()->RemoveSalvage(*object, 1);
    }

    /// <summary>
    /// The strikes of <paramref name="kind"/> (0 small, 1 large, 2 sensor, 3 camera drones) commander
    /// <paramref name="scriptCommander"/> has left set to <paramref name="count"/>, or raised by it
    /// (<paramref name="add"/>). In co-op a player's are every player's: their one pool (CallArtillery spends it so).
    /// </summary>
    int32_t ChangeStrikes(int32_t scriptCommander, int32_t kind, int32_t count, bool add)
    {
        const int32_t commanderId = MCCoopIds::CommanderFromScript(scriptCommander);
        const auto change = [kind, count, add](MCCommander& commander)
        {
            switch (kind)
            {
                case 0:
                    commander.SetNumSmallStrikes(add ? commander.NumSmallStrikes + count : count);
                    break;
                case 1:
                    commander.SetNumLargeStrikes(add ? commander.NumLargeStrikes + count : count);
                    break;
                case 2:
                    commander.SetNumSensorStrikes(add ? commander.NumSensorStrikes + count : count);
                    break;
                case 3:
                    commander.SetNumCameraDrones(add ? commander.NumCameraDrones + count : count);
                    break;
                default:
                    break;
            }
        };

        if (commanderId < 0 || commanderId >= NumCommanders())
        {
            return 0;
        }

        const bool pooled = MCCoopIds::InForce() && MCForces::IsPlayerCommander(commanderId);

        for (int32_t id = 0; id < NumCommanders(); id++)
        {
            if (const std::shared_ptr<MCCommander> commander = CommanderById(id);
                commander != nullptr && (id == commanderId || (pooled && MCForces::IsPlayerCommander(id))))
            {
                change(*commander);
            }
        }

        return 0;
    }

    int32_t SetGateLocks(int32_t partId, int32_t blownOpen, int32_t lockedClosed)
    {
        if (const std::shared_ptr<MCGameObject> object = GameObject(partId);
            object != nullptr && object->ObjectClass == MCObjectClass::Gate)
        {
            static_cast<MCGate&>(*object).BlownOpen = blownOpen;
            static_cast<MCGate&>(*object).LockedClosed = lockedClosed;
        }

        return 0;
    }

    int32_t SetAnimation(int32_t partId, int32_t givenState, int32_t subState)
    {
        const auto state = static_cast<uint32_t>(givenState);
        const std::shared_ptr<MCGameObject> object = IsGroupId(partId) ? nullptr : GameObject(partId);

        if (object == nullptr)
        {
            return 0;
        }

        if (object->ObjectClass == MCObjectClass::Building)
        {
            MCVfxBuildingAppearance& buildingAppearance = *static_cast<MCBuilding&>(*object).Appearance;

            if (state >= buildingAppearance.BuildType->AnimStates.size())
            {
                buildingAppearance.AnimState = -1;
            }
            else
            {
                buildingAppearance.AnimState = static_cast<int32_t>(state);
            }

            buildingAppearance.CurrentFrame = 0;
        }
        else if (object->ObjectClass == MCObjectClass::TreeBuilding)
        {
            static_cast<MCTreeBuilding&>(*object).Appearance->SetTypeId(static_cast<MCActorState>(state),
                                                                        static_cast<uint8_t>(subState));
        }

        return 0;
    }

    int32_t SetBuildingName(int32_t partId, int32_t stringId)
    {
        const std::shared_ptr<MCGameObject> object = GameObject(partId);

        if (object == nullptr || !object->IsBuilding())
        {
            return 0;
        }

        const std::string name = LoadGameString(static_cast<uint32_t>(stringId), 0xfe);

        if (object->ObjectClass == MCObjectClass::Building)
        {
            static_cast<MCBuilding&>(*object).Name = name;
        }

        if (object->ObjectClass == MCObjectClass::TreeBuilding)
        {
            static_cast<MCTreeBuilding&>(*object).Name = name;
        }

        if (object->ObjectClass == MCObjectClass::Turret)
        {
            static_cast<MCTurret&>(*object).Name = name;
        }

        return 0;
    }

    int32_t SetTrainSpeed(int32_t partId, float given)
    {
        const std::shared_ptr<MCGameObject> object = GameObject(partId);

        if (object == nullptr || object->ObjectClass != MCObjectClass::TrainCar)
        {
            return 0;
        }

        std::shared_ptr<MCTrain> train = static_cast<MCTrainCar&>(*object).Train.lock();

        // Port: a car whose train is gone has no speed to set (a host's effect may name one).
        if (train == nullptr)
        {
            return 0;
        }

        float speed = given;

        if (std::fabs(speed) > train->MaxSpeed)
        {
            speed = speed > 0.0f ? train->MaxSpeed : -train->MaxSpeed;
        }

        train->DesiredSpeed = speed;
        return 0;
    }

    /// <summary>
    /// The pilot of the unit the script names <paramref name="partId"/> says line <paramref name="line"/> on this game,
    /// whoever commands it (MCMechWarrior::ScriptedRadioMessage): 0.
    /// </summary>
    int32_t Speak(int32_t partId, int32_t line)
    {
        if (const std::shared_ptr<MCGameObject> object = GameObject(partId);
            object != nullptr && IsMoverClass(object->ObjectClass))
        {
            if (const std::shared_ptr<MCMechWarrior> pilot = static_cast<MCMover&>(*object).GetPilot();
                pilot != nullptr)
            {
                pilot->ScriptedRadioMessage(line);
            }
        }

        return 0;
    }

    /// <summary>
    /// The map's own strike or earthquake at (<paramref name="x"/>, <paramref name="y"/>), as mission/MCEventsScript.h's
    /// MCMapStrike has its numbers: 0.
    /// </summary>
    int32_t Disaster(int32_t kind, float x, float y, float radius, float amount)
    {
        if (kind == MCMapStrike::Earthquake)
        {
            constexpr float Percent = 0.01f;
            MCEarthquake::Start({.Time = ScenarioTime,
                                 .Strength = std::clamp(amount * Percent, 0.0f, 1.0f),
                                 .Centre = MCVector2D(x, y),
                                 .Radius = radius * WorldUnitsPerMeter});
        }
        else if (kind == MCMapStrike::Large || kind == MCMapStrike::Small)
        {
            MCVector3D place(x, y, 0.0f);
            place.Z = MCTerrain::GetTerrainElevation(place);
            CallMapStrike(kind == MCMapStrike::Large, place, static_cast<int32_t>(amount));
        }

        return 0;
    }

    /// <summary>Plays a sound system call when there is a sound system (none in a game without sound): 0.</summary>
    template <typename Play> int32_t WithSound(Play play)
    {
        if (SoundSystem())
        {
            play(*SoundSystem());
        }

        return 0;
    }
}

auto MCAblEffects::Shape(MCAblRoutineKey routine) -> std::optional<MCAblEffectShape>
{
    const auto shaped = std::ranges::find(Shapes, routine, &MCShapedRoutine::Routine);
    return shaped == std::end(Shapes) ? std::nullopt : std::optional(shaped->Shape);
}

auto MCAblEffects::WellFormed(const MCAblEffect& effect) -> bool
{
    const std::optional<MCAblEffectShape> shape = Shape(effect.Routine);
    return shape.has_value() && effect.Integers.size() == shape->Integers && effect.Reals.size() == shape->Reals &&
           std::ranges::all_of(effect.Reals, [](float value) { return std::isfinite(value); });
}

auto MCAblEffects::Apply(const MCAblEffect& effect) -> int32_t
{
    Assert(WellFormed(effect), static_cast<int32_t>(effect.Routine),
           " MCAblEffects::Apply: an effect of a routine not made here, or with the wrong numbers ");
    const std::vector<int32_t>& n = effect.Integers;
    const std::vector<float>& r = effect.Reals;

    switch (effect.Routine)
    {
        case Key::SetObjectiveTimer:
            return Scenario()->SetObjectiveTimer(n[0], r[0] * MillisecondsASecond, r[1]);
        case Key::SetObjectiveStatus:
            return Scenario()->Objectives.SetStatus(n[0], static_cast<uint32_t>(n[1]));
        case Key::SetObjectiveType:
            return Scenario()->Objectives.SetType(n[0], static_cast<uint32_t>(n[1]));
        case Key::SetObjectivePos:
        {
            Scenario()->Objectives.SetPosition(n[0], r[0], r[1], r[2]);
            return 0;
        }
        case Key::PlayDigitalMusic:
            return WithSound([&](MCSoundSystem& sound) { sound.PlayAblDigitalMusic(n[0]); });
        case Key::StopMusic:
            return WithSound([](MCSoundSystem& sound) { sound.StopAblMusic(); });
        case Key::PlaySoundEffect:
            return WithSound([&](MCSoundSystem& sound) { sound.PlayAblsfx(n[0]); });
        case Key::PlayVideo:
            return WithSound([&](MCSoundSystem& sound) { sound.PlayAblVideo(n[0]); });
        case Key::PlayBetty:
            // A guest's game without sound plays none; the host's script reads what Betty answers.
            return SoundSystem() != nullptr ? SoundSystem()->PlayBettySample(static_cast<uint32_t>(n[0])) : 0;
        case Key::ObjectChangeSides:
            return ChangeSides(n[0], n[1]);
        case Key::SetCaptured:
            return SetCaptured(n[0]);
        case Key::SetCaptureable:
            return SetCaptureable(n[0], n[1]);
        case Key::SetPotentialContact:
            return SetPotentialContact(n[0], n[1]);
        case Key::SetObjectActive:
            return SetActive(n[0], n[1]);
        case Key::ObjectCreate:
            return Create(n[0]);
        case Key::SetRevealed:
            return Reveal(n[0], r[0], r[1], r[2]);
        case Key::SetSalvage:
            return AddSalvage(n[0], n[1], n[2]);
        case Key::SetSalvageStatus:
            return SetSalvageStatus(n[0], n[1]);
        case Key::LockGateOpen:
            return SetGateLocks(n[0], 1, 0);
        case Key::LockGateClosed:
            return SetGateLocks(n[0], 0, 1);
        case Key::ReleaseGateLock:
            return SetGateLocks(n[0], 0, 0);
        case Key::SetAnimation:
            return SetAnimation(n[0], n[1], n[2]);
        case Key::SetBuildingName:
            return SetBuildingName(n[0], n[1]);
        case Key::SetTrainSpeed:
            return SetTrainSpeed(n[0], r[0]);
        case Key::PlaySpeech:
            return Speak(n[0], n[1]);
        case Key::SetStrikes:
            return ChangeStrikes(n[0], n[1], n[2], false);
        case Key::AddStrikes:
            return ChangeStrikes(n[0], n[1], n[2], true);
        case Key::CallStrikeEx:
            return Disaster(n[0], r[0], r[1], r[2], r[3]);
        default:
            return 0;
    }
}

auto MCAblEffects::Tell(const MCAblEffect& effect) -> void
{
    if (!KeepsEffects())
    {
        return;
    }

    // What's held goes with the effects first (MCMultiPlayer::SendHeldUpdates): a guest would set the count, then spend
    // the strike called before it, or find none left to call (as after one that takes strikes away).
    if ((effect.Routine == Key::SetStrikes || effect.Routine == Key::AddStrikes) && MultiPlayer()->HoldsStrikes())
    {
        MultiPlayer()->SendHeldUpdates();
    }

    KeepForGuests(effect);
}

auto MCAblEffects::Make(const MCAblEffect& effect) -> int32_t
{
    Tell(effect);
    return Apply(effect);
}

auto MCAblEffects::Keep(const MCAblEffect& effect) -> void
{
    Assert(WellFormed(effect), static_cast<int32_t>(effect.Routine), " MCAblEffects::Keep: an effect not made here ");
    Kept.push_back(effect);
}

auto MCAblEffects::TakeKept() -> std::vector<MCAblEffect>
{
    return std::exchange(Kept, {});
}

auto MCAblEffects::ForgetKept() -> void
{
    Kept.clear();
}
