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
    constexpr float FrameSeconds = 1.0f / 30.0f;
    constexpr int32_t BridgeMission = 3;
    MCEarthquake::Force({.Time = QuakeStart, .Bridge = true});
    REQUIRE(MCTestGame::StartMission(BridgeMission));
    REQUIRE(MCEarthquake::Planned().has_value());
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
