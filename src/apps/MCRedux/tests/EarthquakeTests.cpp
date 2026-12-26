#include "stdafx.h"
#include "MCTest.h"
#include "TestGame.h"
#include "abl/MCAblRoutineList.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCEarthquake.h"
#include "mission/MCMission.h"
#include "object/MCBattleMech.h"
#include "object/MCMiscTerrainObject.h"
#include "object/MCObjectList.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "save/MCBattleSave.h"

#include <algorithm>
#include <cmath>
#include <iostream>

// mission/MCEarthquake.h in a real mission: the tremor hurts nothing, the main shock damages buildings (a whole one never
// falls), brings down one bridge span and trips mechs, and all of it is over when it says.

namespace
{
    constexpr float FrameSeconds = 1.0f / 30.0f;

    /// <summary>What an earthquake can change, counted.</summary>
    struct Damage
    {
        int32_t Structures = 0;
        int32_t Hurt = 0;
        int32_t Down = 0;
        int32_t Spans = 0;
        int32_t SpansDown = 0;
        int32_t Mechs = 0;
        int32_t Falling = 0;
    };

    Damage Count()
    {
        Damage damage;

        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> base : *list)
            {
                const auto object = std::static_pointer_cast<MCGameObject>(base);

                switch (object->ObjectClass)
                {
                    case MCObjectClass::Building:
                    case MCObjectClass::TreeBuilding:
                    case MCObjectClass::Turret:
                    {
                        ++damage.Structures;
                        damage.Hurt += object->GetDamage() > 0.0f ? 1 : 0;
                        damage.Down += object->IsDestroyed() != 0 ? 1 : 0;
                        break;
                    }
                    case MCObjectClass::MiscTerrainObject:
                    {
                        if (static_cast<MCMiscTerrainObject&>(*object).Kind == MCMiscTerrainKind::Bridge)
                        {
                            ++damage.Spans;
                            damage.SpansDown += object->IsDestroyed() != 0 ? 1 : 0;
                        }

                        break;
                    }
                    case MCObjectClass::BattleMech:
                    {
                        ++damage.Mechs;
                        damage.Falling += static_cast<MCMover&>(*object).PilotingCheckPending ? 1 : 0;
                        break;
                    }
                    default:
                        break;
                }
            }
        }

        return damage;
    }
}

TEST_CASE_ISOLATED("an earthquake warns, then damages buildings, trips mechs and drops one bridge span")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr float QuakeStart = 3.0f;
    constexpr float MainShock = QuakeStart + 5.6f;
    constexpr float AllOver = QuakeStart + 23.0f;
    constexpr int32_t BridgeMission = 3;
    MCEarthquake::Force({.Time = QuakeStart, .Bridge = true});
    REQUIRE(MCTestGame::StartMission(BridgeMission));
    REQUIRE(MCEarthquake::MayCome());
    const Damage before = Count();
    REQUIRE(before.Structures > 0);
    REQUIRE(before.Mechs > 0);

    const auto runTo = [&](float time)
    {
        int32_t tripped = 0;

        while (ScenarioTime < time)
        {
            MCTestGame::RunFrame(FrameSeconds);
            tripped = std::max(tripped, Count().Falling);
        }

        return tripped;
    };

    // The tremor: shaking, and nothing hurt.
    CHECK_EQ(runTo(MainShock - 1.0f), 0);
    CHECK_EQ(Count().Hurt, before.Hurt);
    CHECK_EQ(Count().SpansDown, before.SpansDown);

    int32_t tripped = runTo(MainShock + 1.0f);
    CHECK(MCEarthquake::Shaking() > 0.9f);
    tripped = std::max(tripped, runTo(AllOver));
    CHECK(tripped > 0);
    const Damage after = Count();
    CHECK(after.Hurt > before.Hurt);
    CHECK(after.SpansDown > before.SpansDown);
    CHECK_EQ(MCEarthquake::Shaking(), 0.0f);
    std::cout << std::format("  {} of {} buildings hurt, {} down; {} of {} bridge spans down\n", after.Hurt,
                             after.Structures, after.Down, after.SpansDown, after.Spans);

    // Saved after it and loaded in a game just started, whose clock is at 0: nothing of it happens again
    // (a mech its last shock tripped is still to check its footing).
    const std::string saved = MCBattleSave::Write();
    ScenarioTime = 0.0f;
    const std::string mission = Mission()->Scenarios[static_cast<size_t>(Mission()->CurrentScenario)];
    REQUIRE(Mission()->RestoreBattle(mission, saved).has_value());
    constexpr float LoadedSeconds = 2.0f;
    CHECK_EQ(runTo(ScenarioTime + LoadedSeconds), after.Falling);
    CHECK_EQ(Count().Hurt, after.Hurt);
    CHECK_EQ(Count().Down, after.Down);
    CHECK_EQ(Count().SpansDown, after.SpansDown);
}

/// <summary>
/// An event's earthquake: the buildings within its radius are damaged and no others, and a battle saved between its
/// shocks still has the rest of it to come.
/// </summary>
TEST_CASE_ISOLATED("an event's earthquake damages what is near it, and a battle saved during it goes on with it")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr int32_t Town = 3;
    constexpr float Radius = 2000.0f;
    REQUIRE(MCTestGame::StartMission(Town));
    CHECK(!MCEarthquake::MayCome());

    const auto runTo = [](float time)
    {
        while (ScenarioTime < time)
        {
            MCTestGame::RunFrame(FrameSeconds);
        }
    };

    struct Structure
    {
        int32_t Part = 0;
        MCVector3D At;
        float Damage = 0.0f;
    };

    const auto structures = []
    {
        std::vector<Structure> found;

        for (const std::shared_ptr<MCObjectList>& list : ObjectList()->Lists())
        {
            for (const std::shared_ptr<MCBaseObject> base : *list)
            {
                if (base->ObjectClass == MCObjectClass::Building)
                {
                    const auto building = std::static_pointer_cast<MCGameObject>(base);
                    found.push_back({building->PartId, building->GetPosition(), building->GetDamage()});
                }
            }
        }

        return found;
    };

    runTo(1.0f);
    const std::vector<Structure> before = structures();
    REQUIRE(!before.empty());
    const MCVector2D centre(before.front().At.X, before.front().At.Y);
    const float start = ScenarioTime;
    MCEarthquake::Start({.Time = start, .Strength = 1.0f, .Centre = centre, .Radius = Radius});
    CHECK(MCEarthquake::MayCome());
    runTo(start + 6.0f);
    const std::vector<Structure> during = structures();
    REQUIRE_EQ(during.size(), before.size());
    int32_t hurt = 0;
    int32_t apart = 0;

    for (size_t i = 0; i < before.size(); i++)
    {
        const bool isNear = std::hypot(before[i].At.X - centre.X, before[i].At.Y - centre.Y) <= Radius;
        const bool isHurt = during[i].Damage > before[i].Damage;
        CHECK(isNear || !isHurt);
        hurt += isHurt ? 1 : 0;
        apart += isNear ? 0 : 1;
    }

    CHECK(hurt > 0);
    CHECK(apart > 0);

    // Between the main shock's first and its next: the battle loaded has the rest, and the aftershock with it.
    const std::string saved = MCBattleSave::Write();
    CHECK(saved.contains("Quakes"));
    ScenarioTime = 0.0f;
    const std::string mission = Mission()->Scenarios[static_cast<size_t>(Mission()->CurrentScenario)];
    REQUIRE(Mission()->RestoreBattle(mission, saved).has_value());
    CHECK_EQ(MCEarthquake::Unfinished().size(), 1);

    // As many as three events may start at one moment, of fifty actions each: the save has them all, and is read.
    constexpr size_t AtOnce = 150;

    while (MCEarthquake::Unfinished().size() < AtOnce)
    {
        MCEarthquake::Start({.Time = ScenarioTime, .Strength = 0.0f, .Centre = centre, .Radius = 0.0f});
    }

    REQUIRE(Mission()->RestoreBattle(mission, MCBattleSave::Write()).has_value());
    CHECK_EQ(MCEarthquake::Unfinished().size(), AtOnce);
    REQUIRE(Mission()->RestoreBattle(mission, saved).has_value());
    CHECK_EQ(MCEarthquake::Unfinished().size(), 1);
    MCTestGame::RunFrame(FrameSeconds);
    CHECK(MCEarthquake::Shaking() > 0.2f);
    const float first = structures().front().Damage;
    runTo(start + 8.0f);
    CHECK(structures().front().Damage > first);
    runTo(start + 20.0f);
    CHECK(MCEarthquake::Shaking() > 0.0f);
    runTo(start + 24.0f);
    CHECK_EQ(MCEarthquake::Shaking(), 0.0f);
    CHECK_EQ(MCEarthquake::Unfinished().size(), 0);
    CHECK(!MCBattleSave::Write().contains("Quakes"));
}
