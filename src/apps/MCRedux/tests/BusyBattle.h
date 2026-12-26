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
class MCTeam;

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

    /// <summary>The HD settings that only show, and the ones that change play (BRAKING, MoreUnits, RepairWalkOut).</summary>
    enum class MCHdKind
    {
        Looks,
        Play,
    };

    /// <summary>Every HD setting of <paramref name="kind"/> as Redux HD starts with it, or as the original's game.</summary>
    void SetHd(MCHdKind kind, bool on);

    void Attack(MCMover& unit, const std::shared_ptr<MCGameObject>& target);

    /// <summary>The team the player fights: the clan's for an Inner Sphere player, else the Inner Sphere's.</summary>
    std::shared_ptr<MCTeam> EnemyTeam();

    /// <summary>How many 'Mechs were ordered to jump, of those that can.</summary>
    struct MCJumps
    {
        int32_t Ordered = 0;
        int32_t Can = 0;
    };

    /// <summary>
    /// Each of the player's units in play ordered to attack the enemy's unit in play nearest it and pursue it, as a
    /// player sends a lance into a fight. With <paramref name="jumps"/>, each 'Mech that can jump jumps toward it
    /// instead, half as far as its jets reach or as it is, whichever is nearer; with <paramref name="falls"/> too, its
    /// pilot has no jumping skill.
    /// </summary>
    MCJumps AttackNearest(bool jumps, bool falls);

    /// <summary>
    /// Orders for any mission, by turn and by the battle alone, so the same battle gets the same ones: attacks, jumps,
    /// walks along a way of several points, strikes, and units told to withdraw.
    /// </summary>
    void SendInto(int32_t turn);

    /// <summary>The battle's orders and hits, by turn, the same every time.</summary>
    void Stage(int32_t turn);

    /// <summary>
    /// Port-only: the mission a long fight is staged in, and its turns: a battle of many units on both sides, for the
    /// maths and the orders a short one never reaches.
    /// </summary>
    inline constexpr int32_t LongFightSegment = 24;
    inline constexpr int32_t LongFightTurns = 3600;

    /// <summary>
    /// The long fight's orders before turn <paramref name="turn"/>: every so often the player's units left are put down
    /// near the enemy's, and between, they're sent into it as <see cref="SendInto"/> does (attacks, jumps, strikes, ways of
    /// several points, a withdrawal), with a tree by the enemy set on fire.
    /// </summary>
    void LongFight(int32_t turn);

    /// <summary>
    /// Where the camera looks at the battle: on the tank and the tree as they burn and fall, then on a jump, a mech's walk
    /// and one that paces.
    /// </summary>
    MCVector3D InView(int32_t turn);
}
