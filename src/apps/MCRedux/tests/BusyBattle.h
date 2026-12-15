#pragma once

// Port-only: one busy battle, the same orders and hits each time it is played: what the tests of drawing and of saving
// play.

#include "MCTest.h"
#include "lib/MCVector3D.h"
#include "object/MCObjectList.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"

class MCGameObject;
class MCMover;

namespace MCBusyBattle
{
    /// <summary>The mission the battle is staged in: it has burning tanks, jumping mechs, marines, walls and trees.</summary>
    inline constexpr int32_t StageSegment = 10;
    inline constexpr float TurnSeconds = 1.0f / 15.0f;
    inline constexpr int32_t StageTurns = 900;

    /// <summary>The explosive tanks of the map, one lit by the battle and one away from it.</summary>
    inline constexpr int32_t NearTankPart = 68736;
    inline constexpr int32_t FarTankPart = 51976;
    inline constexpr int32_t PlayerPart = 0x200;
    inline constexpr int32_t SecondLancePart = 524;
    inline constexpr int32_t LanceUnits = 4;
    inline constexpr int32_t EnemyPart = 944;
    inline constexpr int32_t FarEnemyPart = 983;
    /// <summary>An enemy gate and a pop-up turret, both away from where the camera looks.</summary>
    inline constexpr int32_t GatePart = 49808;
    inline constexpr int32_t TurretPart = 50112;
    /// <summary>A script's first timer (settimer).</summary>
    inline constexpr int16_t ScriptTimer = 7;

    template <typename T> std::shared_ptr<T> ObjectOf(int32_t partId)
    {
        std::shared_ptr<T> object = std::static_pointer_cast<T>(ObjectList()->FindObjectFromPart(partId));
        REQUIRE(object != nullptr);
        return object;
    }

    void Attack(MCMover& unit, const std::shared_ptr<MCGameObject>& target);

    /// <summary>The battle's orders and hits, by turn, the same every time.</summary>
    void Stage(int32_t turn);

    /// <summary>
    /// Where the camera looks at the battle: on the tank and the tree as they burn and fall, then on a jump, a mech's walk
    /// and one that paces.
    /// </summary>
    MCVector3D InView(int32_t turn);
}
