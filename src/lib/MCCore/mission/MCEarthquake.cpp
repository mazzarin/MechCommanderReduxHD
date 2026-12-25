#include "stdafx.h"
#include "mission/MCEarthquake.h"
#include "abl/MCAblRoutineList.h"
#include "lib/MCDice.h"
#include "lib/MCFitIniFile.h"
#include "main/MCMissionGlobals.h"
#include "network/MCMultiPlayer.h"
#include "object/MCBattleMech.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCObjectList.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "object/MCWeaponShotInfo.h"
#include "sprite/MCParticles.h"

namespace
{
    using MCEarthquake::MCQuake;

    constexpr std::string_view Block = "Earthquake";

    /// <summary>A part of the shaking: from when, how long it takes to build, holds and dies away, and how hard.</summary>
    struct Phase
    {
        float Start = 0.0f;
        float Rise = 0.0f;
        float Hold = 0.0f;
        float Fall = 0.0f;
        float Strength = 0.0f;
    };

    /// <summary>The seconds are the earthquake's own, from its tremor's start.</summary>
    constexpr std::array Phases{
        Phase{.Start = 0.0f, .Rise = 1.0f, .Hold = 1.5f, .Fall = 1.5f, .Strength = 0.25f},
        Phase{.Start = 5.0f, .Rise = 0.4f, .Hold = 4.5f, .Fall = 3.0f, .Strength = 1.0f},
        Phase{.Start = 19.0f, .Rise = 0.4f, .Hold = 1.5f, .Fall = 2.0f, .Strength = 0.5f},
    };

    /// <summary>
    /// A shock: when it strikes, whether mechs check their footing, and the least and most of its own damage level it
    /// does a building, in percent.
    /// </summary>
    struct Shock
    {
        float At = 0.0f;
        bool Footing = false;
        int32_t LeastDamage = 0;
        int32_t MostDamage = 0;
        bool Bridge = false;
    };

    constexpr std::array Shocks{
        Shock{.At = 5.6f, .Footing = true, .LeastDamage = 10, .MostDamage = 35},
        Shock{.At = 7.4f, .Footing = false, .LeastDamage = 5, .MostDamage = 20, .Bridge = true},
        Shock{.At = 9.0f, .Footing = true},
        Shock{.At = 19.5f, .Footing = true, .LeastDamage = 5, .MostDamage = 20},
    };

    /// <summary>
    /// A bridge falls only with no unit this near the span that goes, in world units (six map tiles): the spans joined
    /// to it go too.
    /// </summary>
    constexpr float BridgeClear = 128.0f * 6.0f;
    /// <summary>How wide the dust off a building is each way, in pixels.</summary>
    constexpr float BuildingDust = 24.0f;
    constexpr float Percent = 0.01f;

    struct State
    {
        std::optional<MCQuake> Quake;
        std::optional<MCQuake> Forced;
        /// <summary>The mission's time at the last frame: a shock strikes in the frame that passes it.</summary>
        float Last = 0.0f;
        std::optional<float> Rumble;
    };

    State& TheState()
    {
        static State state;
        return state;
    }

    /// <summary>Whether <paramref name="at"/> came between the last frame and this one.</summary>
    bool Reached(float at, float last, float now)
    {
        return last < at && at <= now;
    }

    void Hit(MCGameObject& object, float damage)
    {
        MCWeaponShotInfo shot;
        shot.Init(nullptr, -1, damage, 0, 0.0f);
        object.HandleWeaponHit(shot, 0);
    }

    /// <summary>Every standing mech checks its footing, as after a hit to its leg.</summary>
    void CheckFooting()
    {
        for (const std::shared_ptr<MCObjectList>& list : AllMechLists())
        {
            for (const std::shared_ptr<MCBaseObject> object : *list)
            {
                if (object->ObjectClass != MCObjectClass::BattleMech)
                {
                    continue;
                }

                auto& mech = static_cast<MCBattleMech&>(*object);

                if (mech.IsDisabled() == 0 && mech.IsJumping() == 0)
                {
                    mech.PilotingCheck(0, 0.0f);
                }
            }
        }
    }

    /// <summary>Whether an earthquake's shocks damage <paramref name="object"/>: what stands on the ground as a building.</summary>
    bool IsStructure(const MCBaseObject& object)
    {
        switch (object.ObjectClass)
        {
            case MCObjectClass::Building:
            case MCObjectClass::TreeBuilding:
            case MCObjectClass::Turret:
                return true;
            default:
                return false;
        }
    }

    /// <summary>The objects of every list that <paramref name="wanted"/> takes, held: what's done to them adds to the lists.</summary>
    template <typename Wanted> std::vector<std::shared_ptr<MCGameObject>> Objects(Wanted&& wanted)
    {
        std::vector<std::shared_ptr<MCGameObject>> found;

        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> object : *list)
            {
                if (wanted(*object))
                {
                    found.push_back(std::static_pointer_cast<MCGameObject>(object));
                }
            }
        }

        return found;
    }

    void DamageStructures(const Shock& shock, float strength)
    {
        for (const std::shared_ptr<MCGameObject>& structure : Objects(IsStructure))
        {
            uint32_t level = 0;

            if (structure->IsDestroyed() != 0 || !GetDamageLevel(*structure, level))
            {
                continue;
            }

            const int32_t percent = shock.LeastDamage + RandomNumber(shock.MostDamage - shock.LeastDamage + 1);
            Hit(*structure, static_cast<float>(level) * static_cast<float>(percent) * Percent * strength);
            MCParticles::AddDust(structure->GetPosition(), BuildingDust);
        }
    }

    /// <summary>Brings down one span of a bridge, any of those with no unit near.</summary>
    void DropBridge()
    {
        std::vector<std::shared_ptr<MCGameObject>> spans = Objects(
            [](const MCBaseObject& object)
            {
                return object.ObjectClass == MCObjectClass::MiscTerrainObject &&
                       static_cast<const MCMiscTerrainObject&>(object).Kind == MCMiscTerrainKind::Bridge;
            });

        for (const std::shared_ptr<MCObjectList>& list : AllMechLists())
        {
            for (const std::shared_ptr<MCBaseObject> unit : *list)
            {
                const MCVector3D at = std::static_pointer_cast<MCGameObject>(unit)->GetPosition();
                std::erase_if(spans,
                              [&](const std::shared_ptr<MCGameObject>& span)
                              {
                                  const MCVector3D where = span->GetPosition();
                                  return std::hypot(where.X - at.X, where.Y - at.Y) < BridgeClear;
                              });
            }
        }

        std::erase_if(spans, [](const std::shared_ptr<MCGameObject>& span) { return span->IsDestroyed() != 0; });
        uint32_t level = 0;

        if (spans.empty())
        {
            return;
        }

        if (const auto& span = spans[RandomNumber(static_cast<int32_t>(spans.size()))]; GetDamageLevel(*span, level))
        {
            Hit(*span, static_cast<float>(level));
        }
    }
}

std::optional<MCQuake> MCEarthquake::Read(MCFitIniFile& file)
{
    if (file.SeekBlock(Block) != 0)
    {
        return std::nullopt;
    }

    const MCFitResult<float> time = file.Read<float>("Time");

    if (!time || *time < 0.0f)
    {
        SDL_Log("MCEarthquake: the scenario's [Earthquake] has no Time; none happens");
        return std::nullopt;
    }

    const MCFitResult<float> strength = file.Read<float>("Strength");
    const MCFitResult<bool> bridge = file.Read<bool>("Bridge");
    return MCQuake{
        .Time = *time, .Strength = strength ? std::clamp(*strength, 0.0f, 1.0f) : 1.0f, .Bridge = bridge && *bridge};
}

void MCEarthquake::Set(const std::optional<MCQuake>& quake)
{
    State& state = TheState();
    state.Quake = MultiPlayer() != nullptr ? std::nullopt : state.Forced.has_value() ? state.Forced : quake;
    Resume();
}

void MCEarthquake::Resume()
{
    State& state = TheState();
    state.Last = ScenarioTime;
    state.Rumble.reset();
}

void MCEarthquake::Force(const MCQuake& quake)
{
    TheState().Forced = quake;
}

const std::optional<MCQuake>& MCEarthquake::Planned()
{
    return TheState().Quake;
}

void MCEarthquake::Update()
{
    State& state = TheState();
    // A clock put back starts the shocks from there.
    const float last = std::exchange(state.Last, ScenarioTime);

    if (!state.Quake.has_value() || ScenarioTime < last)
    {
        return;
    }

    const MCQuake quake = *state.Quake;

    for (const Phase& phase : Phases)
    {
        if (Reached(quake.Time + phase.Start, last, ScenarioTime))
        {
            state.Rumble = phase.Strength * quake.Strength;
        }
    }

    for (const Shock& shock : Shocks)
    {
        if (!Reached(quake.Time + shock.At, last, ScenarioTime))
        {
            continue;
        }

        if (shock.Footing)
        {
            CheckFooting();
        }

        if (shock.MostDamage > 0)
        {
            DamageStructures(shock, quake.Strength);
        }

        if (shock.Bridge && quake.Bridge)
        {
            DropBridge();
        }
    }
}

float MCEarthquake::Shaking()
{
    const State& state = TheState();

    if (!state.Quake.has_value())
    {
        return 0.0f;
    }

    const float since = ScenarioTime - state.Quake->Time;
    float most = 0.0f;

    for (const Phase& phase : Phases)
    {
        const float at = since - phase.Start;
        const float falling = at - phase.Rise - phase.Hold;

        if (at <= 0.0f || falling >= phase.Fall)
        {
            continue;
        }

        const float share = at < phase.Rise ? at / phase.Rise : falling > 0.0f ? 1.0f - falling / phase.Fall : 1.0f;
        most = std::max(most, share * phase.Strength);
    }

    return most * state.Quake->Strength;
}

std::optional<float> MCEarthquake::TakeRumble()
{
    return std::exchange(TheState().Rumble, std::nullopt);
}
