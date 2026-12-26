#include "stdafx.h"
#include "mission/MCEarthquake.h"
#include "abl/MCAblRoutineList.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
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
    /// <summary>
    /// How much of an earthquake is felt far from it, from twice its radius on: it is only seen and heard there. It fades
    /// to this from the edge of its radius.
    /// </summary>
    constexpr float FarShare = 0.3f;

    struct State
    {
        /// <summary>The mission's own, if any, and those its events have started.</summary>
        std::vector<MCQuake> Quakes;
        bool Expected = false;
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

    /// <summary>Whether <paramref name="at"/> came between the last frame and this one: one that starts now comes next.</summary>
    bool Reached(float at, float last, float now)
    {
        return last <= at && at < now;
    }

    float DistanceFrom(const MCQuake& quake, const MCVector3D& at)
    {
        return quake.Centre.has_value() ? std::hypot(quake.Centre->X - at.X, quake.Centre->Y - at.Y) : 0.0f;
    }

    /// <summary>Whether <paramref name="quake"/> damages what stands at <paramref name="at"/>.</summary>
    bool Strikes(const MCQuake& quake, const MCVector3D& at)
    {
        return DistanceFrom(quake, at) <= quake.Radius;
    }

    /// <summary>How much of <paramref name="quake"/> is felt where the player looks, 0 to 1.</summary>
    float Felt(const MCQuake& quake)
    {
        const std::shared_ptr<MCCamera> camera = ActiveMainCamera();

        if (!quake.Centre.has_value() || quake.Radius <= 0.0f || camera == nullptr)
        {
            return 1.0f;
        }

        const float past = DistanceFrom(quake, camera->GetPosition()) / quake.Radius - 1.0f;
        return std::lerp(1.0f, FarShare, std::clamp(past, 0.0f, 1.0f));
    }

    /// <summary>How hard <paramref name="quake"/> shakes at <paramref name="since"/> its start, at its middle.</summary>
    float ShakingAt(const MCQuake& quake, float since)
    {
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

        return most * quake.Strength;
    }

    /// <summary>Whether this game does the damage: the host's of a multiplayer game, which tells the others.</summary>
    bool Decides()
    {
        return MultiPlayer() == nullptr || MultiPlayer()->IsServer != 0;
    }

    /// <summary>
    /// Damages <paramref name="object"/> as an explosion does, in every game of a match: a hit is told in quarters of a
    /// point, so many at most, and more in another hit (MCWeaponHitChunk).
    /// </summary>
    void Hit(MCGameObject& object, float damage)
    {
        constexpr float Quarters = 4.0f;
        constexpr float Most = 255.0f;

        for (float left = std::floor(damage * Quarters) / Quarters; left > 0.0f; left -= Most)
        {
            MCWeaponShotInfo shot;
            shot.Init(nullptr, -1, std::min(left, Most), 0, 0.0f);
            object.HandleWeaponHit(shot, MultiPlayer() != nullptr ? 1 : 0);
        }
    }

    /// <summary>Every standing mech in reach checks its footing, as after a hit to its leg.</summary>
    void CheckFooting(const MCQuake& quake)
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

                if (mech.IsDisabled() == 0 && mech.IsJumping() == 0 && Strikes(quake, mech.GetPosition()))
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

    void DamageStructures(const Shock& shock, const MCQuake& quake)
    {
        for (const std::shared_ptr<MCGameObject>& structure : Objects(IsStructure))
        {
            uint32_t level = 0;

            if (structure->IsDestroyed() != 0 || !Strikes(quake, structure->GetPosition()) ||
                !GetDamageLevel(*structure, level))
            {
                continue;
            }

            if (Decides())
            {
                const int32_t percent = shock.LeastDamage + RandomNumber(shock.MostDamage - shock.LeastDamage + 1);
                Hit(*structure, static_cast<float>(level) * static_cast<float>(percent) * Percent * quake.Strength);
            }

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

    void Strike(const MCQuake& quake, const Shock& shock)
    {
        if (shock.Footing)
        {
            CheckFooting(quake);
        }

        if (shock.MostDamage > 0)
        {
            DamageStructures(shock, quake);
        }

        if (shock.Bridge && quake.Bridge && Decides())
        {
            DropBridge();
        }
    }

    bool IsOver(const MCQuake& quake)
    {
        const Phase& last = Phases.back();
        return ScenarioTime > quake.Time + last.Start + last.Rise + last.Hold + last.Fall;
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
    state.Quakes.clear();
    state.Expected = false;

    // A mission's own isn't among what a room's games agree on.
    if (const std::optional<MCQuake>& own = state.Forced.has_value() ? state.Forced : quake;
        own.has_value() && MultiPlayer() == nullptr)
    {
        state.Quakes.push_back(*own);
    }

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

void MCEarthquake::Start(const MCQuake& quake)
{
    TheState().Quakes.push_back(quake);
}

void MCEarthquake::Expect()
{
    TheState().Expected = true;
}

bool MCEarthquake::MayCome()
{
    return TheState().Expected || !TheState().Quakes.empty();
}

std::vector<MCQuake> MCEarthquake::Unfinished()
{
    std::vector<MCQuake> quakes = TheState().Quakes;
    std::erase_if(quakes, [](const MCQuake& quake) { return !quake.Centre.has_value() || IsOver(quake); });
    return quakes;
}

void MCEarthquake::Update()
{
    State& state = TheState();
    // A clock put back starts the shocks from there.
    const float last = std::exchange(state.Last, ScenarioTime);

    if (ScenarioTime < last)
    {
        return;
    }

    for (const MCQuake& quake : state.Quakes)
    {
        for (const Phase& phase : Phases)
        {
            if (Reached(quake.Time + phase.Start, last, ScenarioTime))
            {
                state.Rumble = std::max(state.Rumble.value_or(0.0f), phase.Strength * quake.Strength * Felt(quake));
            }
        }

        for (const Shock& shock : Shocks)
        {
            if (Reached(quake.Time + shock.At, last, ScenarioTime))
            {
                Strike(quake, shock);
            }
        }
    }

    std::erase_if(state.Quakes, IsOver);
}

float MCEarthquake::Shaking()
{
    float most = 0.0f;

    for (const MCQuake& quake : TheState().Quakes)
    {
        most = std::max(most, ShakingAt(quake, ScenarioTime - quake.Time) * Felt(quake));
    }

    return most;
}

std::optional<float> MCEarthquake::TakeRumble()
{
    return std::exchange(TheState().Rumble, std::nullopt);
}
