#include "stdafx.h"
#include "mission/MCOrdersScript.h"

#include "mission/MCMissionSource.h"
#include "network/MCMapUnits.h"
#include "network/MCScriptEvents.h"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <utility>

namespace
{
    /// <summary>How near an enemy wakes a unit in ambush, in metres (DredAmbush01's).</summary>
    constexpr int32_t AmbushRange = 125;
    /// <summary>How far a unit follows what it fights, in metres (the Dred scripts').</summary>
    constexpr int32_t DisengageRange = 650;
    /// <summary>What an enemy must be worth to a unit before it fights it when any will do (the library's).</summary>
    constexpr int32_t AnyValue = 1;
    /// <summary>What a unit sent to destroy another thinks of it, against its other targets (DredKill01's).</summary>
    constexpr int32_t SoughtRating = 99999;
    /// <summary>How long a unit that withdraws goes on before it is told again, in seconds.</summary>
    constexpr int32_t WithdrawAgain = 10;
    /// <summary>How near a repair bay a unit goes before it asks to be mended, in metres (a player's: 100).</summary>
    constexpr int32_t BayReach = 50;
    /// <summary>
    /// Port fix (Redux HD): how near one its way can end in it, in metres. From farther off the game plans the way by the
    /// map's areas, of which the ground under a building is none: up to 0.9.7 such a unit never set off.
    /// </summary>
    constexpr int32_t BayNear = 200;
    /// <summary>How far before a bay, to the south as its way in is, one from farther off goes: two tiles.</summary>
    constexpr int32_t BayFront = 256;
    /// <summary>
    /// How long one that a bay took waits before it asks how it stands, in seconds: each order to go in begins its walk
    /// again.
    /// </summary>
    constexpr int32_t AskAgain = 3;
    /// <summary>
    /// What a unit that focuses its fire thinks of the enemy most of its side fires at, against its other targets: 1998's
    /// makes twice as much of the one it is firing at, half as much again of one that fires at it, and four times as much
    /// of one near it as of one its longest weapon just reaches. So it leaves the one it is firing at only for one that it
    /// would else like better; at 6 it leaves it for nearly any, which made a map much harder.
    /// </summary>
    constexpr int32_t SharedRating = 2;

    /// <summary>
    /// What every unit of the script shares: starting an order as a unit fresh in the mission would, going on to the next,
    /// and going after a unit wherever it is.
    /// </summary>
    constexpr std::string_view Head = R"( that have more than one, or one a ready-made script can't do.
//  The MechCommander Redux HD map editor writes this file anew with each save of the mission.

module MissionOrders : integer;

const
    #include_ "OConst.abi"
    #include_ "UnitConst.abi"

type

var

    static integer UnitNumber;      // which unit this is, from its values
    static integer Order;           // the order it is on, from 1
    static integer Stage;           // 0: not begun
    static real    Began;           // the mission's time when it began
    static boolean Again;           // it has started over from the first
    static boolean Asleep;          // it is shut down, in ambush
    static integer Told;            // how many times an event has given it orders
    static integer Cause;           // why its order is over: 0 when it is done
    static integer LastCause;       // and why the one before was
    static real    GoalX;
    static real    GoalY;
{WayOutVariables}{RepairVariables}{PreferVariables}{ToldVariables}
    integer Result;
    boolean Over;
    path    Route;

//----------------------------------------------------------------------------------------
function Init;

    code

        Orders.defaultBrainInit;
        Orders.initOrders;
        Order = 1;
        Stage = 0;
        Began = 0.0;
        Again = FALSE;
        Asleep = FALSE;
        Told = 0;
        Cause = 0;
        LastCause = 0;
{RepairInit}{PreferInit}{ToldInit}
endfunction;
{RateFunction}
//----------------------------------------------------------------------------------------
//  An order begins as it would for a unit fresh in the mission.
//----------------------------------------------------------------------------------------
function Begin(boolean Run, integer Tactic, real Engage, boolean Fire);

    code

{BeginAsNew}
        SetSpeed(Run);
        SetTactic(Tactic);
        SetDisEngageRadius({DisengageRange});
        SetEngageRadius(Engage);    // the longer of the two holds for both

        // One with nothing left to fire doesn't stop for an enemy: it would stand there for ever.
        if (Fire OR (getWeaponShots({WorkingWeapons}) == 0)) then
            MoveAndFireON;
        else
            MoveAndFireOFF;
        endif;

        Orders.initOrders;
        Stage = 1;
        Began = gametime;
{ToldBegin}
endfunction;

//----------------------------------------------------------------------------------------
function NextOrder;

    code

        orderWait(0.0, TRUE);       // it stops, and forgets its target

        if (Asleep) then
            orderPowerUp;
            Asleep = FALSE;
        endif;

        Order = Order + 1;
        Stage = 0;
        LastCause = Cause;
        Cause = 0;
{RepairOver}{PreferOver}{ToldOver}
endfunction;

//----------------------------------------------------------------------------------------
//  Whether a unit withdrew from the battle: isDeadOrFled knows only of a force's.
//----------------------------------------------------------------------------------------
function HasLeft(integer Unit) : boolean;

    var

        position Anywhere;

    code

        getObjectPosition(Unit, Anywhere);
        return(inArea(Unit, Anywhere, -1.0, {HasLeft}));

endfunction;

//----------------------------------------------------------------------------------------
//  What the unit has left of itself, in percent.
//----------------------------------------------------------------------------------------
function Strength : real;

    var

        real Left;

    code

        Left = getUnitStatus({OwnStrength});

        if (Left <= 0.0) then
            Left = getUnitStatus(Me);   // an earlier game's
        endif;

        return(Left);

endfunction;

//----------------------------------------------------------------------------------------
//  Goes after a unit wherever it is, and fights it first.
//----------------------------------------------------------------------------------------
function GoAfter(integer Unit);

    var

        position Place;

    code

        if (Stage == 1) then
{NoneSought}            Stage = 2;
        endif;

        if (isDeadOrFled(Unit) OR HasLeft(Unit)) then
            Over = TRUE;
            return;
        endif;

{PreferSought}        if (Stage == 2) then
            getObjectPosition(Unit, Place);
            GoalX = Place[0];
            GoalY = Place[1];
            Stage = 3;
        endif;

        Result = MoveTo(GoalX, GoalY);

        if (Result <> INCOMPLETE) then
            Stage = 2;              // there: where is it now?
        endif;

        if ((getWeaponShots({WorkingWeapons}) == 0) AND ((Result <> INCOMPLETE) OR (getTarget(Me) == Unit))) then
            Over = TRUE;            // it has come to it, with nothing left to fire
            {Impossible}
        endif;

        if (Result == FAILED) then
            getObjectPosition(Unit, Place);

            if ((Place[0] == GoalX) AND (Place[1] == GoalY) AND (getTarget(Me) <> Unit)) then
                Over = TRUE;        // it stands where there is no way to it, nor a shot at it
                {Impossible}
            endif;
        endif;

endfunction;

//----------------------------------------------------------------------------------------
//  Goes to a building and attacks it. One it was called away from, to be mended, it goes back to.
//----------------------------------------------------------------------------------------
function DestroyAt(integer Building, real X, real Y);

    code

        if (Stage == 1) then
            if (MoveTo(X, Y) <> INCOMPLETE) then
                Stage = 2;          // there, or as near as it can get
            endif;
        endif;

        if ((Stage > 1) AND (getWeaponShots({WorkingWeapons}) == 0)) then
            Over = TRUE;                // it has come to it, with nothing left to fire
            {Impossible}
            return;
        endif;

        if (Stage > 1) then
            if (AttackObject(Building, FALSE, FALSE) <> FAILED) then
                Stage = 3;
            else
                if (Stage == 3) then
                    Stage = 1;      // it is away from it
                else
                    Over = TRUE;    // from as near as it gets, its weapons don't reach
                    {Impossible}
                endif;
            endif;
        endif;

endfunction;
)";

    // What Head has besides when a unit withdraws.

    constexpr std::string_view WayOutVariables =
        R"(    static real[{Ways}] WayX;          // the ways off the map
    static real[{Ways}] WayY;
    static integer WayCount;
)";
    constexpr std::string_view WayOutFunctions = R"(
//----------------------------------------------------------------------------------------
//  Chooses the nearest of the ways off the map that are left, the last in the list from now on.
//----------------------------------------------------------------------------------------
function NearestWay;

    var

        integer  Place;
        integer  Chosen;
        real     Nearest;
        real     Far;
        position Way;

    code

        Chosen = -1;

        for Place = 0 to (WayCount - 1) do
            Way[0] = WayX[Place];
            Way[1] = WayY[Place];
            Way[2] = 0.0;
            Far = distanceToPosition(Me, Way);

            if ((Chosen < 0) OR (Far < Nearest)) then
                Chosen = Place;
                Nearest = Far;
            endif;
        endfor;

        if (Chosen >= 0) then
            GoalX = WayX[Chosen];
            GoalY = WayY[Chosen];
            WayX[Chosen] = WayX[WayCount - 1];
            WayY[Chosen] = WayY[WayCount - 1];
            WayX[WayCount - 1] = GoalX;
            WayY[WayCount - 1] = GoalY;
        endif;

endfunction;

//----------------------------------------------------------------------------------------
//  Runs off the map the nearest way, firing as it goes, and is gone. 1998's order to withdraw only runs from an enemy
//  that is near.
//----------------------------------------------------------------------------------------
function Leave;

    code

        if (Stage == 1) then
{WaysOut}
            WayCount = {WayCount};
            SetSpeed(TRUE);
            MoveAndFireON;
            NearestWay;
            Stage = 2;
        endif;

        if ((Stage == 2) AND (WayCount > 0)) then
            Result = MoveTo(GoalX, GoalY);

            if (Result == FAILED) then
                WayCount = WayCount - 1;
                NearestWay;         // is there another?
            endif;

            if (Result == SUCCESS) then
                WayCount = 0;
            endif;
        endif;

        if (WayCount < 1) then
            if ((Stage == 2) OR (gametime - GoalX > {WithdrawAgain}.0)) then
                Result = Withdraw;
                GoalX = gametime;   // when it was told
                Stage = 3;
            endif;
        endif;

endfunction;
)";

    // What it has besides when an event gives a unit the order it is on, to do in another way.

    constexpr std::string_view BeginAsNew = "        Orders.defaultBrainInit;";
    constexpr std::string_view BeginOrGoOn = R"(        if (Stage == 0) then
            Orders.defaultBrainInit;
        endif;                      // else it goes on from where it is on its way, with its target)";
    constexpr std::string_view GoOnFunction = R"(
//----------------------------------------------------------------------------------------
//  Its new orders begin with the one it is on, done in another way: it neither stops nor starts over.
//----------------------------------------------------------------------------------------
function GoOn;

    code

        Stage = -1;
        LastCause = Cause;
        Cause = 0;
{ToldOver}
endfunction;
)";

    // What it has besides when a unit goes for repairs.

    constexpr std::string_view RepairVariables =
        R"(    static integer[{Bays}] Bays;       // the repair bays for its kind
    static integer BayCount;        // -1: not listed yet
    static integer Bay;             // the one it goes to, by its place in the list; -1 for none
    static real    Asked;           // when it last asked to be mended
    static boolean Front;           // it goes to the ground before it first
    static boolean Away;            // it left its place for one
    static real    LeftX;
    static real    LeftY;
)";
    constexpr std::string_view RepairInit = R"(        BayCount = -1;
        Bay = -1;
        Asked = 0.0;
        Front = FALSE;
        Away = FALSE;
)";
    constexpr std::string_view RepairOver = R"(
        if (Bay >= 0) then
            orderPowerUp;           // it was being mended
        endif;

        Bay = -1;
        Asked = 0.0;
        Away = FALSE;
)";
    constexpr std::string_view RepairFunctions = R"(
//----------------------------------------------------------------------------------------
//  Walks, and fires as it does, whatever its order says.
//----------------------------------------------------------------------------------------
function WalkTo(real X, real Y) : integer;

    var

        boolean Fires;
        integer Walked;

    code

        Fires = (getIntegerMemory(I_MOVE_AND_FIRE) <> NO);
        MoveAndFireON;
        Walked = MoveTo(X, Y);

        if (NOT Fires) then
            MoveAndFireOFF;
        endif;

        return(Walked);

endfunction;

//----------------------------------------------------------------------------------------
//  Badly damaged, it goes to the nearest repair bay of its side and is mended there. Its order waits.
//----------------------------------------------------------------------------------------
function GoesForRepairs(real Share) : boolean;

    var

        integer  Place;
        integer  Answer;
        real     Nearest;
        position Goal;

    code

        if (Bay < 0) then
            if ((BayCount < 1) OR Asleep OR (Strength > Share)) then
                return(FALSE);
            endif;

            for Place = 0 to (BayCount - 1) do
                if (Bays[Place] <> 0) then
                    if ((NOT isDead(Bays[Place])) AND (objectSide(Bays[Place]) == objectSide(Me))) then
                        if ((Bay < 0) OR (distanceToObject(Me, Bays[Place]) < Nearest)) then
                            Bay = Place;
                            Nearest = distanceToObject(Me, Bays[Place]);
                        endif;
                    endif;
                endif;
            endfor;

            if (Bay < 0) then
                return(FALSE);
            endif;

            Front = TRUE;

            if (NOT Away) then
                LeftX = CurrentX;
                LeftY = CurrentY;
                Away = TRUE;
            endif;
        endif;

        if (isDead(Bays[Bay])) then
            orderPowerUp;           // it may have been in it, shut down
            Bay = -1;               // is there another?
            Asked = 0.0;
            return(FALSE);
        endif;

        Answer = -1;

        if (distanceToObject(Me, Bays[Bay]) <= {BayReach}) then
            if ((Asked > 0.0) AND (gametime - Asked < {AskAgain}.0)) then
                return(TRUE);       // it is on its way in
            endif;

            Answer = getFixed(Me, Bays[Bay], {MendsVehicles});
        else
            if (objectSide(Bays[Bay]) <> objectSide(Me)) then
                Bay = -1;           // it was captured: is there another?
                Asked = 0.0;
                return(FALSE);
            endif;

            getObjectPosition(Bays[Bay], Goal);

            if (Front) then
                if (distanceToObject(Me, Bays[Bay]) > {BayNear}) then
                    if (WalkTo(Goal[0], Goal[1] - {BayFront}) <> FAILED) then
                        return(TRUE);
                    endif;
                endif;

                Front = FALSE;      // it is near, or can't get there: to the bay itself
                setIntegerMemory(I_MOVE_STATUS, NOT_MOVING);
            endif;

            if (WalkTo(Goal[0], Goal[1]) <> FAILED) then
                return(TRUE);
            endif;
        endif;

        if ((Answer == 0) OR (Answer == 3)) then
            Asked = gametime;
            return(TRUE);           // it goes in, or it is being mended
        endif;

        Asked = 0.0;

        if ((Answer == 4) OR (Answer == 5)) then
            if (getIntegerMemory(I_MOVE_STATUS) <> NOT_MOVING) then
                orderWait(0.0, FALSE);      // another is: it waits its turn here, not in the other's way out
                setIntegerMemory(I_MOVE_STATUS, NOT_MOVING);
            endif;

            FireAtWill;
            return(TRUE);
        endif;

        if (Answer == 6) then       // mended
            if (Strength <= Share) then
                BayCount = 0;       // what is left of it can't be
            endif;
        else
            if (Answer <> 9) then   // it can't be mended there; at 9 it is another side's now
                Bays[Bay] = 0;
            endif;
        endif;

        orderPowerUp;               // taken while it was mended there, a bay leaves it shut down
        Bay = -1;
        return(FALSE);

endfunction;

//----------------------------------------------------------------------------------------
//  Attacks from its place, where it goes back to once it is mended.
//----------------------------------------------------------------------------------------
function AttackFromPlace;

    code

        if (Away) then
            Away = (WalkTo(LeftX, LeftY) == INCOMPLETE);
        else
            Result = Attack;
        endif;

endfunction;
)";

    // What it has besides when a unit prefers an enemy to its other targets.

    constexpr std::string_view RateFunction = R"(
//----------------------------------------------------------------------------------------
//  What it thinks of an enemy against its other targets. The library's MakeTarget does so in an assert, which the game
//  leaves out. Its list keeps no more than one from pass to pass.
//----------------------------------------------------------------------------------------
function Rate(integer Enemy, real Rating);

    var

        boolean Listed;

    code

        Listed = NewTarget(Enemy, Rating);

endfunction;

//----------------------------------------------------------------------------------------
//  For the rest of this pass and until the next, it prefers an enemy to its other targets. Each pass begins without one, so
//  that nothing it does instead of its order (going to be mended) keeps the preference.
//----------------------------------------------------------------------------------------
function PreferNone;

    code

        if (Preferred <> 0) then
            Rate(Preferred, REMOVE_FROM_LIST);
            Preferred = 0;
        endif;

endfunction;

function Prefer(integer Enemy, real Rating);

    code

        PreferNone;
        Rate(Enemy, Rating);
        Preferred = Enemy;

endfunction;
)";
    constexpr std::string_view PreferVariables =
        R"(    static integer Preferred;       // the enemy it prefers to its other targets; 0 for none
)";
    constexpr std::string_view PreferInit = R"(        Preferred = 0;
)";
    constexpr std::string_view PreferOver = R"(        PreferNone;
)";

    /// <summary>What a unit sent after another does in each pass.</summary>
    constexpr std::string_view PreferSought = "        Prefer(Unit, {SoughtRating});\n\n";
    /// <summary>The same where another order is to go after one without fighting it first.</summary>
    constexpr std::string_view PreferSoughtOrNot = R"(        if (NOT AnyEnemy) then
            Prefer(Unit, {SoughtRating});
        endif;

)";
    constexpr std::string_view AnyEnemyVariable =
        "    static boolean AnyEnemy;        // whether it fights the one it goes after as any other\n";
    constexpr std::string_view AnyEnemyInit = "        AnyEnemy = FALSE;\n";
    /// <summary>
    /// A script none of whose units is sent after another keeps the line it had, which does nothing: its file stays the
    /// same.
    /// </summary>
    constexpr std::string_view NoneSought = "            MakeTarget(Unit, {SoughtRating});\n";

    // What it has besides when a unit focuses its fire.

    constexpr std::string_view FocusFunction = R"(
//----------------------------------------------------------------------------------------
//  Whether it can prefer an enemy because its side fires at it: a unit in the battle that its weapons reach from where it
//  is, for it goes after none for this. Not a building: the library gives those it is told of to another side.
//----------------------------------------------------------------------------------------
function CanShare(integer Enemy, real Reach) : boolean;

    var

        integer Class;

    code

        Class = objectClass(Enemy);

        if ((Class <> MECH_CLASS) AND (Class <> VEHICLE_CLASS) AND (Class <> ELEMENTAL_CLASS)) then
            return(FALSE);
        endif;

        if (distanceToObject(Me, Enemy) > Reach) then
            return(FALSE);
        endif;

        return(NOT (isDeadOrFled(Enemy) OR HasLeft(Enemy)));

endfunction;

//----------------------------------------------------------------------------------------
//  In a fight, it prefers the enemy that most units of its side fire at, by their part numbers from First to Last. It
//  counts itself too, so they all come to the same one; of two alike, the one with the lower number.
//----------------------------------------------------------------------------------------
function FocusFire(integer First, integer Last);

    var

        integer[{MostMates}] Enemies;       // no more than those that fire at them
        integer[{MostMates}] Count;
        integer Known;              // how many enemies are counted
        integer Mate;
        integer Enemy;
        integer Place;
        integer Shared;             // the one most of them fire at
        integer Most;
        real[3] Reach;              // of its shortest weapon, its best range, of its longest weapon

    code

        if (getTarget(Me) < 1) then
            return;
        endif;

        getWeaponRanges(Me, Reach);
        Known = 0;

        for Mate = First to Last do
            Enemy = getTarget(Mate);

            if (Enemy > 0) then
                if (isDeadOrFled(Mate) OR HasLeft(Mate)) then
                    Enemy = 0;      // it keeps the target it had last
                endif;
            endif;

            if (Enemy > 0) then
                for Place = 0 to (Known - 1) do
                    if (Enemies[Place] == Enemy) then
                        Count[Place] = Count[Place] + 1;
                        Enemy = 0;
                    endif;
                endfor;
            endif;

            if (Enemy > 0) then
                if (CanShare(Enemy, Reach[2])) then
                    Enemies[Known] = Enemy;
                    Count[Known] = 1;
                    Known = Known + 1;
                endif;
            endif;
        endfor;

        Shared = 0;
        Most = 0;

        for Place = 0 to (Known - 1) do
            if ((Count[Place] > Most) OR ((Count[Place] == Most) AND (Enemies[Place] < Shared))) then
                Shared = Enemies[Place];
                Most = Count[Place];
            endif;
        endfor;

        if (Shared <> 0) then
            Prefer(Shared, {SharedRating});
        endif;

endfunction;
)";

    // What a match's units tell the other games, and go on from in one that has become the host (MCOrdersTold).
    constexpr std::string_view ToldVariables =
        R"(    static real    Since;           // when the order it goes on with began, in a new host's game; else -1
)";
    constexpr std::string_view ToldInit = R"(
        Since = -1.0;

        if ({UnitsOrder}[UnitNumber] > 0) then
            Order = {UnitsOrder}[UnitNumber];   // the host before this game told it
            Since = {UnitsSince}[UnitNumber];
            Told = -1;
        endif;
)";
    constexpr std::string_view ToldBegin = R"(
        if (Since < 0.0) then
            {TellsOrder}
        else
            Began = Since;          // it was on it before this game was the host
            Since = -1.0;
        endif;
)";
    constexpr std::string_view ToldOver = R"(        Since = -1.0;
)";

    /// <summary>How the script's body begins: each unit's own function follows, by its number.</summary>
    constexpr std::string_view Body = R"(
//----------------------------------------------------------------------------------------
code

    initOrders;
    Over = FALSE;
)";

    std::string Flag(bool value)
    {
        return value ? "TRUE" : "FALSE";
    }

    /// <summary>Has a unit tell the other games of <paramref name="told"/> which order it is on.</summary>
    std::string TellsOrder(const MCOrdersTold& told)
    {
        return std::format("sendMessage({}, UnitNumber * {} + Order - {});", MCOrdersTold::Code, told.Orders,
                           MCScriptEvents::ParamLimit);
    }

    std::string CauseIs(MCOrderCause cause)
    {
        return std::format("Cause = {};", static_cast<int32_t>(cause));
    }

    /// <summary>Whether the unit has <paramref name="percent"/> of itself left or less, as the script asks it.</summary>
    std::string IsDamagedTo(int32_t percent)
    {
        return std::format("Strength <= {}.0", percent);
    }

    /// <summary>
    /// Whether <paramref name="order"/> has a unit stay in the battle and fight: not where it does nothing, or leaves. It
    /// goes for repairs only on such an order.
    /// </summary>
    bool StaysToFight(const MCScriptOrder& order)
    {
        return order.Do != MCUnitOrder::None && order.Do != MCUnitOrder::Withdraw;
    }

    /// <summary>
    /// Whether a unit on <paramref name="now"/> that is given <paramref name="given"/> goes on with it: they are one, but
    /// for how it moves and fights and what ends it. Not one it does in steps of its own, nor one it does later.
    /// </summary>
    bool GoesOnWith(const MCScriptOrder& now, const MCScriptOrder& given)
    {
        constexpr std::array<MCUnitOrder, 7> Going = {
            MCUnitOrder::Attack,     MCUnitOrder::Sentry,       MCUnitOrder::Guard, MCUnitOrder::GoTo,
            MCUnitOrder::PatrolLoop, MCUnitOrder::PatrolLinear, MCUnitOrder::Escort};
        return std::ranges::contains(Going, given.Do) && given.Delay == 0 && now.Do == given.Do &&
               now.Path == given.Path && now.Rounds == given.Rounds && now.Target == given.Target &&
               now.Direction == given.Direction;
    }

    /// <summary>
    /// Has <paramref name="use"/> take each order of <paramref name="lists"/>, which are a unit's one after another with an
    /// end after each, with its number.
    /// </summary>
    template <typename Use> void ForEachOrder(const std::vector<const std::vector<MCScriptOrder>*>& lists, Use&& use)
    {
        size_t number = 1;

        for (const std::vector<MCScriptOrder>* list : lists)
        {
            for (const MCScriptOrder& order : *list)
            {
                use(order, number++, *list);
            }

            // The list's end.
            number++;
        }
    }

    /// <summary>
    /// The unit's orders, by their numbers, that it goes on with when an event gives it <paramref name="given"/>
    /// (<see cref="GoesOnWith"/>). Not those themselves, of an event that happens once: it is on none of them yet.
    /// </summary>
    std::vector<size_t> GoesOnFrom(const std::vector<const std::vector<MCScriptOrder>*>& lists,
                                   const MCScriptGivenOrders& given)
    {
        std::vector<size_t> numbers;
        ForEachOrder(lists,
                     [&](const MCScriptOrder& order, size_t number, const std::vector<MCScriptOrder>& of)
                     {
                         if ((given.Again || &of != &given.Orders) && GoesOnWith(order, given.Orders.front()))
                         {
                             numbers.push_back(number);
                         }
                     });
        return numbers;
    }

    /// <summary>A unit's lists of orders, one after another: its own, and each an event gives it.</summary>
    std::vector<const std::vector<MCScriptOrder>*> ListsOf(const MCScriptUnitOrders& unit)
    {
        std::vector<const std::vector<MCScriptOrder>*> lists = {&unit.Orders};
        std::ranges::transform(unit.Given, std::back_inserter(lists),
                               [](const MCScriptGivenOrders& given) { return &given.Orders; });
        return lists;
    }

    /// <summary>
    /// Whether <paramref name="unit"/> is sent after another in one of its orders, which it fights first or, for
    /// <paramref name="isAnyEnemy"/>, as it does any other.
    /// </summary>
    bool IsSentAfter(const MCScriptUnitOrders& unit, bool isAnyEnemy)
    {
        return std::ranges::any_of(
            ListsOf(unit),
            [isAnyEnemy](const std::vector<MCScriptOrder>* list)
            {
                return std::ranges::any_of(
                    *list, [isAnyEnemy](const MCScriptOrder& order)
                    { return order.Do == MCUnitOrder::DestroyUnit && order.AnyEnemy == isAnyEnemy; });
            });
    }

    bool SeeksUnit(const MCScriptUnitOrders& unit)
    {
        return IsSentAfter(unit, false);
    }

    /// <summary>Whether an event gives <paramref name="unit"/> orders that it may go on with.</summary>
    bool MayGoOn(const MCScriptUnitOrders& unit)
    {
        return std::ranges::any_of(unit.Given, [lists = ListsOf(unit)](const MCScriptGivenOrders& given)
                                   { return !GoesOnFrom(lists, given).empty(); });
    }

    /// <summary>Whether <paramref name="unit"/> leaves an enemy worth little to it alone in one of its orders.</summary>
    bool ChoosesTargets(const MCScriptUnitOrders& unit)
    {
        return std::ranges::any_of(
            ListsOf(unit), [](const std::vector<MCScriptOrder>* list)
            { return std::ranges::any_of(*list, [](const MCScriptOrder& order) { return order.LeastValue > 0; }); });
    }

    /// <summary>
    /// Whether the script of <paramref name="units"/> has both: units that fight first the one they are sent after, and units
    /// that don't.
    /// </summary>
    bool SeekBothWays(const std::vector<MCScriptUnitOrders>& units)
    {
        return std::ranges::any_of(units, SeeksUnit) &&
               std::ranges::any_of(units, [](const MCScriptUnitOrders& unit) { return IsSentAfter(unit, true); });
    }

    /// <summary>One of a unit's orders, written into its function's list of them.</summary>
    class MCOrderWriter
    {
    public:
        MCOrderWriter(MCScriptText& text, const MCScriptUnitOrders& unit, bool seekBothWays)
            : _text(text)
            , _unit(unit)
            , _mayGoOn(MayGoOn(unit))
            , _choosesTargets(ChoosesTargets(unit))
            , _seekBothWays(seekBothWays)
        {
        }

        /// <summary>
        /// Writes <paramref name="order"/>, the unit's order <paramref name="number"/>, of a list that begins with its
        /// order <paramref name="first"/>.
        /// </summary>
        void Write(const MCScriptOrder& order, size_t number, size_t first)
        {
            _text.Line(3, std::format("case {}:", number));
            _text.Line(4, std::format("// {}", MCMissionWords::Orders[static_cast<size_t>(order.Do)]));

            if (order.Do == MCUnitOrder::StartOver)
            {
                _text.Line(4, std::format("Order = {};", first));
                _text.Line(4, "Again = TRUE;");
                _text.Line(4, "endcase;");
                return;
            }

            BeginOrder(4, order);

            if (order.Delay > 0)
            {
                // The first order's is from the mission's start, as a unit's with that order alone.
                _text.Line(4, number > 1 ? std::format("if (gametime - Began < {}.0) then", order.Delay)
                                         : std::format("if ((gametime < {0}.0) OR (Again AND (gametime - Began < "
                                                       "{0}.0))) then",
                                                       order.Delay));
                Attack(5);
                _text.Line(4, "else");
                Do(order, 5);
                _text.Line(4, "endif;");
            }
            else
            {
                Do(order, 4);
            }

            Until(order);
            _text.Line(4, "endcase;");
        }

        /// <summary>
        /// Writes what the unit does past <paramref name="last"/>, the last order of a list with another after it.
        /// </summary>
        void WriteEnd(size_t number, const MCScriptOrder& last)
        {
            _text.Line(3, std::format("case {}:", number));
            WriteAfterLast(4, last);
            _text.Line(4, "endcase;");
        }

        /// <summary>
        /// Writes what it does past the last order: it attacks, as that order had it fight, else as a new unit's orders have
        /// it. It begins as an order does, or it would go on without what the last one took from it (None's, its weapons).
        /// </summary>
        void WriteAfterLast(int32_t level, const MCScriptOrder& last)
        {
            BeginOrder(level, StaysToFight(last)
                                  ? last
                                  : MCScriptOrder{.Do = MCUnitOrder::Attack, .Engage = MCMissionOrders{}.Engage});
            Attack(level, "// after the last one");
        }

    private:
        /// <summary>Begins <paramref name="order"/> the first time the unit comes to it.</summary>
        void BeginOrder(int32_t level, const MCScriptOrder& order)
        {
            _text.Line(level, _mayGoOn ? "if (Stage <= 0) then" : "if (Stage == 0) then");
            _text.Line(level + 1, std::format("Begin({}, {}, {}.0, {});", Flag(order.Run), order.Tactic, order.Engage,
                                              Flag(order.MoveAndFire)));

            // After the engage radius, which it would else cut.
            if (order.Chase > 0)
            {
                _text.Line(level + 1, std::format("SetDisEngageRadius({}.0);", (std::max)(order.Chase, order.Engage)));
            }

            // Every order of a unit with one says its own: one it goes on with keeps the last's.
            if (_choosesTargets)
            {
                _text.Line(level + 1,
                           std::format("SetMinimumActionRating({}.0);", (std::max)(order.LeastValue, AnyValue)));
            }

            _text.Line(level, "endif;");
        }

        /// <summary>It fights what comes near its place; <paramref name="note"/> is the line's comment.</summary>
        void Attack(int32_t level, std::string_view note = "")
        {
            // Where the lines' comments begin, from the start of the call.
            const int32_t column = note.empty() ? 0 : 40 - level * 4;
            _text.Line(level, std::format("{:<{}}{}", _unit.RepairsAt > 0 ? "AttackFromPlace;" : "Result = Attack;",
                                          column, note));
        }

        /// <summary>Over once <paramref name="call"/> says the order is no longer under way.</summary>
        void OverAfter(int32_t level, std::string_view call)
        {
            _text.Line(level, std::format("Result = {};", call));
            _text.Line(level, "Over = (Result <> INCOMPLETE);");
            _text.Line(level, "if (Result == FAILED) then");
            _text.Line(level + 1, CauseIs(MCOrderCause::Impossible));
            _text.Line(level, "endif;");
        }

        void Route(const std::vector<MCScriptPlace>& path, int32_t level)
        {
            for (size_t i = 0; i < path.size(); i++)
            {
                _text.Line(level, std::format("Route[{}, 0] = {}.0; Route[{}, 1] = {}.0;", i, path[i].X, i, path[i].Y));
            }
        }

        void Patrol(const MCScriptOrder& order, int32_t level)
        {
            // Without rounds, more than a mission lasts.
            constexpr int32_t WithoutEnd = 99999;
            // The library counts each way of a patrol there and back; and it reads outside a path of one point.
            const bool isThereAndBack = order.Do == MCUnitOrder::PatrolLinear && order.Path.size() > 1;
            const int32_t cycles = isThereAndBack ? order.Rounds * 2 : order.Rounds;
            Route(order.Path, level);
            OverAfter(level, std::format("Patrol(Route, {}, {}, {})", order.Path.size(),
                                         isThereAndBack ? "PATROL_BACK_AND_FORTH" : "PATROL_CIRCLE",
                                         cycles > 0 ? cycles : WithoutEnd));
        }

        /// <summary>Whether an enemy is within <paramref name="range"/> of the unit, as the script asks it.</summary>
        std::string EnemyWithin(int32_t range) const
        {
            std::string anyNear;

            for (const std::string_view force : _unit.Enemies)
            {
                anyNear += std::format("{}(inHotSpot({}, CurrentX, CurrentY, {}.0))", anyNear.empty() ? "" : " OR ",
                                       force, range);
            }

            return anyNear.empty() ? "FALSE" : anyNear;
        }

        void Destroy(const MCScriptOrder& order, int32_t level)
        {
            _text.Line(level, std::format("if (isDead({})) then", order.Target));
            _text.Line(level + 1, "Over = TRUE;");
            _text.Line(level, "else");
            _text.Line(level + 1,
                       std::format("DestroyAt({}, {}.0, {}.0);", order.Target, order.Path.at(0).X, order.Path.at(0).Y));
            _text.Line(level, "endif;");
        }

        void Ambush(int32_t level)
        {
            _text.Line(level, "if (Stage == 1) then");
            _text.Line(level + 1, "orderPowerDown;");
            _text.Line(level + 1, "Asleep = TRUE;");
            _text.Line(level + 1, "Stage = 2;");
            _text.Line(level, "endif;");
            _text.Line(level, std::format("if (beenHit OR {}) then", EnemyWithin(AmbushRange)));
            _text.Line(level + 1, "Over = TRUE;");
            _text.Line(level, "endif;");
        }

        /// <summary>None: neither moves nor fights (DredNull01).</summary>
        void Nothing(int32_t level)
        {
            _text.Line(level, "if (Stage == 1) then");

            for (const std::string_view call : {"SetEngageRadius(0.0);", "IdentifySensorContactsOFF;",
                                                "MoveToEngageOFF;", "StopFighting;", "ReturnFireOFF;", "Stage = 2;"})
            {
                _text.Line(level + 1, call);
            }

            _text.Line(level, "endif;");
        }

        void Do(const MCScriptOrder& order, int32_t level)
        {
            const bool isAboutOne = order.Do == MCUnitOrder::Guard || order.Do == MCUnitOrder::DestroyStructure ||
                                    order.Do == MCUnitOrder::DestroyUnit || order.Do == MCUnitOrder::Escort;

            // What it is about is no longer on the map.
            if (isAboutOne && order.Target == 0)
            {
                _text.Line(level, "Over = TRUE;");
                return;
            }

            switch (order.Do)
            {
                case MCUnitOrder::Attack:
                    Attack(level);
                    break;
                case MCUnitOrder::Sentry:
                    _text.Line(level, "Result = Sentry(MyX, MyY);");
                    break;
                case MCUnitOrder::Guard:
                    OverAfter(level, std::format("Guard({})", order.Target));
                    break;
                case MCUnitOrder::GoTo:
                {
                    Route(order.Path, level);
                    OverAfter(level, std::format("MovePath(Route, {})", order.Path.size()));
                    break;
                }
                case MCUnitOrder::PatrolLoop:
                case MCUnitOrder::PatrolLinear:
                    Patrol(order, level);
                    break;
                case MCUnitOrder::DestroyStructure:
                    Destroy(order, level);
                    break;
                case MCUnitOrder::DestroyUnit:
                {
                    if (_seekBothWays)
                    {
                        _text.Line(level, std::format("AnyEnemy = {};", order.AnyEnemy ? "TRUE" : "FALSE"));
                    }

                    _text.Line(level, std::format("GoAfter({});", MCPartInScript(order.Target)));
                    break;
                }
                case MCUnitOrder::Ambush:
                    Ambush(level);
                    break;
                case MCUnitOrder::Escort:
                {
                    _text.Line(level, std::format("if (HasLeft({})) then", MCPartInScript(order.Target)));
                    _text.Line(level + 1, "Over = TRUE;");
                    _text.Line(level, "else");
                    OverAfter(level + 1,
                              std::format("Escort({}, {}.0)", MCPartInScript(order.Target), order.Direction));
                    _text.Line(level, "endif;");
                    break;
                }
                case MCUnitOrder::None:
                    Nothing(level);
                    break;
                case MCUnitOrder::Withdraw:
                    _text.Line(level, "Leave;");
                    break;
                case MCUnitOrder::StartOver:
                    break;
            }
        }

        void Until(const MCScriptOrder& order)
        {
            const auto over = [this](MCOrderCause cause, const std::string& when)
            {
                _text.Line(4, std::format("if ({}) then", when));
                _text.Line(5, "Over = TRUE;");
                _text.Line(5, CauseIs(cause));
                _text.Line(4, "endif;");
            };

            if (order.UntilSeconds > 0)
            {
                over(MCOrderCause::Seconds, std::format("gametime - Began >= {}.0", order.UntilSeconds));
            }

            if (order.UntilHit)
            {
                over(MCOrderCause::Hit, "beenHit");
            }

            if (order.UntilEnemyWithin > 0)
            {
                over(MCOrderCause::EnemyWithin, EnemyWithin(order.UntilEnemyWithin));
            }

            if (order.UntilDamagedTo > 0)
            {
                over(MCOrderCause::DamagedTo, IsDamagedTo(order.UntilDamagedTo));
            }

            if (order.UntilDestroyed != 0)
            {
                over(MCOrderCause::Destroyed,
                     std::format("isDeadOrFled({0}) OR HasLeft({0})", MCPartInScript(order.UntilDestroyed)));
            }

            if (order.UntilCaptured != 0)
            {
                over(MCOrderCause::Captured, std::format("isCaptured({}) > 0", MCPartInScript(order.UntilCaptured)));
            }
        }

        MCScriptText& _text;
        const MCScriptUnitOrders& _unit;
        const bool _mayGoOn;
        const bool _choosesTargets;
        const bool _seekBothWays;
    };

    /// <summary>
    /// Has a unit go on with what it is doing if that is one of its orders <paramref name="goesOnFrom"/> and has begun, or
    /// let go of it.
    /// </summary>
    void WriteNextOrGoOn(MCScriptText& text, const std::vector<size_t>& goesOnFrom)
    {
        if (goesOnFrom.empty())
        {
            text.Line(5, "NextOrder;");
            return;
        }

        std::string isOnOne;

        for (const size_t number : goesOnFrom)
        {
            isOnOne += std::format("{}(Order == {})", isOnOne.empty() ? "" : " OR ", number);
        }

        text.Line(5, std::format("if ((Stage <> 0) AND ({})) then", isOnOne));
        text.Line(6, "GoOn;");
        text.Line(5, "else");
        text.Line(6, "NextOrder;");
        text.Line(5, "endif;");
    }

    /// <summary>
    /// Has a unit an event has just given orders let go of what it is doing and begin them, or go on with it when they begin
    /// with it; each of its lists' first orders are <paramref name="firsts"/>, its own first. In a match whose games are told of its orders
    /// (<paramref name="isTold"/>), one that goes on with an order in a new host's game begins those it was given last if
    /// that order isn't of them: the host before left first.
    /// </summary>
    void WriteGiven(MCScriptText& text, const MCScriptUnitOrders& unit, const std::vector<size_t>& firsts, bool isTold)
    {
        if (unit.Given.empty())
        {
            return;
        }

        const std::string told = MCTimesToldOf(unit.Number);

        if (isTold)
        {
            text.Line(2, "if (Told < 0) then");
            text.Line(3, std::format("Told = {};", told));
            text.Line(0, "");
            text.Line(3, std::format("switch ({})", MCGivenOrdersOf(unit.Number)));

            for (size_t i = 0; i < unit.Given.size(); i++)
            {
                text.Line(4, std::format("case {}:", unit.Given[i].Number));
                text.Line(5, std::format("if ((Order < {}) OR (Order >= {})) then", firsts[i + 1], firsts[i + 2]));
                text.Line(6, "Told = Told - 1;");
                text.Line(5, "endif;");
                text.Line(5, "endcase;");
            }

            text.Line(3, "endswitch;");
            text.Line(2, "endif;");
            text.Line(0, "");
        }

        text.Line(2, std::format("if (Told <> {}) then", told));
        text.Line(3, std::format("Told = {};", told));
        text.Line(3, CauseIs(MCOrderCause::NewOrders));
        const bool mayGoOn = MayGoOn(unit);

        if (!mayGoOn)
        {
            text.Line(3, "NextOrder;");
        }

        text.Line(0, "");
        text.Line(3, std::format("switch ({})", MCGivenOrdersOf(unit.Number)));

        for (size_t i = 0; i < unit.Given.size(); i++)
        {
            text.Line(4, std::format("case {}:", unit.Given[i].Number));

            if (mayGoOn)
            {
                WriteNextOrGoOn(text, GoesOnFrom(ListsOf(unit), unit.Given[i]));
            }

            text.Line(5, std::format("Order = {};", firsts[i + 1]));
            text.Line(5, "endcase;");
        }

        text.Line(3, "endswitch;");
        text.Line(2, "endif;");
        text.Line(0, "");
    }

    /// <summary>
    /// Ends an order that lasts until the unit is damaged to what it is before it is mended, which would undo that; of
    /// <paramref name="lists"/>, those in which it goes for repairs.
    /// </summary>
    void WriteEndsBeforeRepairs(MCScriptText& text, const std::vector<const std::vector<MCScriptOrder>*>& lists)
    {
        ForEachOrder(lists,
                     [&text](const MCScriptOrder& order, size_t number, const auto&)
                     {
                         if (order.UntilDamagedTo == 0 || !StaysToFight(order))
                         {
                             return;
                         }

                         text.Line(2, std::format("if ((Order == {}) AND ({})) then", number,
                                                  IsDamagedTo(order.UntilDamagedTo)));
                         text.Line(3, "Over = TRUE;");
                         text.Line(3, CauseIs(MCOrderCause::DamagedTo));
                         text.Line(3, "return;");
                         text.Line(2, "endif;");
                         text.Line(0, "");
                     });
    }

    /// <summary>
    /// Writes what a unit does before its orders, which are <paramref name="lists"/> one after another, on those of them
    /// <paramref name="has"/> says; <paramref name="write"/> writes it, from the column it is given.
    /// </summary>
    template <typename Has, typename Write>
    void WriteOnOrders(MCScriptText& text, const std::vector<const std::vector<MCScriptOrder>*>& lists, Has&& has,
                       Write&& write)
    {
        std::string others;
        ForEachOrder(lists,
                     [&](const MCScriptOrder& order, size_t number, const auto&)
                     {
                         if (!has(order))
                         {
                             others += std::format("{}(Order <> {})", others.empty() ? "" : " AND ", number);
                         }
                     });

        if (others.empty())
        {
            write(2);
        }
        else
        {
            text.Line(2, std::format("if ({}) then", others));
            write(3);
            text.Line(2, "endif;");
        }

        text.Line(0, "");
    }

    /// <summary>
    /// Has a unit that goes for repairs do so before its orders, which are <paramref name="lists"/> one after another; but
    /// for those in which it doesn't move, or leaves.
    /// </summary>
    void WriteRepairs(MCScriptText& text, const MCScriptUnitOrders& unit,
                      const std::vector<const std::vector<MCScriptOrder>*>& lists)
    {
        if (unit.RepairsAt == 0)
        {
            return;
        }

        text.Line(2, "if (BayCount < 0) then");

        for (size_t i = 0; i < unit.Bays.size(); i++)
        {
            text.Line(3, std::format("Bays[{}] = {};", i, unit.Bays[i]));
        }

        text.Line(3, std::format("BayCount = {};", unit.Bays.size()));
        text.Line(2, "endif;");

        for (size_t i = 0; i < unit.Bays.size(); i++)
        {
            if (unit.ClosedBays.contains(unit.Bays[i]))
            {
                text.Line(2, std::format("if ({}) then", MCClosedBayOf(unit.Bays[i])));
                text.Line(3, std::format("Bays[{}] = 0;", i));
                text.Line(2, "endif;");
            }
        }

        text.Line(0, "");

        WriteEndsBeforeRepairs(text, lists);
        WriteOnOrders(text, lists, StaysToFight,
                      [&](int32_t level)
                      {
                          text.Line(level, std::format("if (GoesForRepairs({}.0)) then", unit.RepairsAt));
                          text.Line(level + 1, "return;");
                          text.Line(level, "endif;");
                      });
    }

    /// <summary>
    /// Has a unit that focuses its fire do so on its orders, which are <paramref name="lists"/> one after another; but for
    /// those in which it doesn't fight, or goes after one unit.
    /// </summary>
    void WriteFocusFire(MCScriptText& text, const MCScriptUnitOrders& unit,
                        const std::vector<const std::vector<MCScriptOrder>*>& lists)
    {
        if (!unit.Mates.has_value())
        {
            return;
        }

        WriteOnOrders(
            text, lists, [](const MCScriptOrder& order)
            { return StaysToFight(order) && order.Do != MCUnitOrder::DestroyUnit; }, [&](int32_t level)
            { text.Line(level, std::format("FocusFire({}, {});", unit.Mates->First, unit.Mates->Last)); });
    }

    /// <summary><paramref name="text"/> with <paramref name="value"/> in place of its <paramref name="name"/>.</summary>
    void PutIn(std::string& text, std::string_view name, std::string_view value)
    {
        text.replace(text.find(name), name.size(), value);
    }

    /// <summary>Whether <paramref name="orders"/> have the unit withdraw.</summary>
    bool Withdraws(const std::vector<MCScriptOrder>& orders)
    {
        return std::ranges::contains(orders, MCUnitOrder::Withdraw, &MCScriptOrder::Do);
    }

    /// <summary>The functions of a unit that withdraws, by <paramref name="waysOut"/>.</summary>
    std::string WayOutFunctionsBy(const std::vector<MCScriptPlace>& waysOut)
    {
        MCScriptText ways;

        for (size_t i = 0; i < waysOut.size(); i++)
        {
            ways.Line(3, std::format("WayX[{}] = {}.0; WayY[{}] = {}.0;", i, waysOut[i].X, i, waysOut[i].Y));
        }

        std::string functions(WayOutFunctions);
        PutIn(functions, "{WaysOut}\n", std::move(ways).Text());
        PutIn(functions, "{WayCount}", std::to_string(waysOut.size()));
        PutIn(functions, "{WithdrawAgain}", std::to_string(WithdrawAgain));
        return functions;
    }

    /// <summary>
    /// Puts what a match's units tell the other games in <paramref name="head"/>, by <paramref name="told"/>; nothing
    /// without it.
    /// </summary>
    void PutInTold(std::string& head, const std::optional<MCOrdersTold>& told)
    {
        const auto orNone = [&told](std::string_view text) { return told.has_value() ? text : std::string_view(); };
        PutIn(head, "{ToldVariables}", orNone(ToldVariables));
        PutIn(head, "{ToldInit}", orNone(ToldInit));
        PutIn(head, "{ToldBegin}", orNone(ToldBegin));
        PutIn(head, "{ToldOver}", orNone(ToldOver));

        // GoOn's.
        if (head.contains("{ToldOver}"))
        {
            PutIn(head, "{ToldOver}", orNone(ToldOver));
        }

        if (told.has_value())
        {
            PutIn(head, "{UnitsOrder}", MCOrdersTold::OrderName);
            PutIn(head, "{UnitsOrder}", MCOrdersTold::OrderName);
            PutIn(head, "{UnitsSince}", MCOrdersTold::SinceName);
            PutIn(head, "{TellsOrder}", TellsOrder(*told));
        }
    }

    /// <summary>Whether an order of <paramref name="unit"/>'s is about a unit that joins the player.</summary>
    bool NamesJoiningUnit(const MCScriptUnitOrders& unit)
    {
        return std::ranges::any_of(ListsOf(unit),
                                   [](const std::vector<MCScriptOrder>* list)
                                   {
                                       return std::ranges::any_of(*list,
                                                                  [](const MCScriptOrder& order)
                                                                  {
                                                                      return MCIsJoiningUnit(order.Target) ||
                                                                             MCIsJoiningUnit(order.UntilDestroyed) ||
                                                                             MCIsJoiningUnit(order.UntilCaptured);
                                                                  });
                                   });
    }

    /// <summary>The part before the units' own functions.</summary>
    std::string HeadOf(const std::vector<MCScriptUnitOrders>& units, const std::vector<MCScriptPlace>& waysOut,
                       const std::optional<MCOrdersTold>& told)
    {
        std::string head = std::string(MCOrdersScriptMark) + std::string(Head);
        const bool anyRepairs =
            std::ranges::any_of(units, [](const MCScriptUnitOrders& unit) { return unit.RepairsAt > 0; });
        const bool anyFocus =
            std::ranges::any_of(units, [](const MCScriptUnitOrders& unit) { return unit.Mates.has_value(); });
        const bool anySeek = std::ranges::any_of(units, SeeksUnit);
        const bool seekBothWays = SeekBothWays(units);
        const auto ifPrefers = [prefers = anySeek || anyFocus](std::string_view text)
        { return prefers ? text : std::string_view(); };
        const bool anyLeave = std::ranges::any_of(units, &MCOrdersWithdraw);
        const bool anyGoOn = std::ranges::any_of(units, MayGoOn);
        PutIn(head, "{BeginAsNew}", anyGoOn ? BeginOrGoOn : BeginAsNew);
        head += anyGoOn ? GoOnFunction : std::string_view();
        std::string wayOutVariables;

        if (anyLeave)
        {
            wayOutVariables = WayOutVariables;
            const std::string size = std::to_string(std::max<size_t>(waysOut.size(), 1));
            PutIn(wayOutVariables, "{Ways}", size);
            PutIn(wayOutVariables, "{Ways}", size);
            head += WayOutFunctionsBy(waysOut);
        }

        if (anyRepairs)
        {
            head += RepairFunctions;
        }

        if (anyFocus)
        {
            head += FocusFunction;
        }

        const auto orNone = [anyRepairs](std::string_view text) { return anyRepairs ? text : std::string_view(); };
        PutIn(head, "{WayOutVariables}", wayOutVariables);
        PutIn(head, "{RepairVariables}", orNone(RepairVariables));
        PutIn(head, "{RepairInit}", orNone(RepairInit));
        PutIn(head, "{RepairOver}", orNone(RepairOver));
        PutIn(head, "{PreferVariables}",
              std::string(ifPrefers(PreferVariables)) + std::string(seekBothWays ? AnyEnemyVariable : ""));
        PutIn(head, "{PreferInit}", std::string(ifPrefers(PreferInit)) + std::string(seekBothWays ? AnyEnemyInit : ""));
        PutIn(head, "{PreferOver}", ifPrefers(PreferOver));
        PutIn(head, "{RateFunction}", ifPrefers(RateFunction));
        PutIn(head, "{NoneSought}", anySeek ? std::string_view() : NoneSought);
        PutIn(head, "{PreferSought}", seekBothWays ? PreferSoughtOrNot : anySeek ? PreferSought : std::string_view());
        PutInTold(head, told);
        PutIn(head, "{DisengageRange}", std::format("{}.0", DisengageRange));
        PutIn(head, "{SoughtRating}", std::format("{}.0", SoughtRating));
        PutIn(head, "{HasLeft}", std::to_string(MCHasLeft));
        PutIn(head, "{OwnStrength}", std::to_string(MCOwnStrength));
        // As an order begins, of a unit it goes after, and of a building.
        PutIn(head, "{WorkingWeapons}", std::to_string(MCWorkingWeapons));
        PutIn(head, "{WorkingWeapons}", std::to_string(MCWorkingWeapons));
        PutIn(head, "{WorkingWeapons}", std::to_string(MCWorkingWeapons));
        PutIn(head, "{Impossible}", CauseIs(MCOrderCause::Impossible));
        PutIn(head, "{Impossible}", CauseIs(MCOrderCause::Impossible));
        PutIn(head, "{Impossible}", CauseIs(MCOrderCause::Impossible));
        PutIn(head, "{Impossible}", CauseIs(MCOrderCause::Impossible));

        if (anyRepairs)
        {
            size_t most = 1;

            for (const MCScriptUnitOrders& unit : units)
            {
                most = (std::max)(most, unit.Bays.size());
            }

            PutIn(head, "{Bays}", std::to_string(most));
            PutIn(head, "{BayReach}", std::format("{}.0", BayReach));
            PutIn(head, "{BayNear}", std::format("{}.0", BayNear));
            PutIn(head, "{BayFront}", std::format("{}.0", BayFront));
            PutIn(head, "{AskAgain}", std::to_string(AskAgain));
            PutIn(head, "{MendsVehicles}", std::to_string(MCMendsVehicles));
        }

        if (anyFocus)
        {
            int32_t most = 1;

            for (const MCScriptUnitOrders& unit : units)
            {
                most = (std::max)(most, unit.Mates.has_value() ? unit.Mates->Last - unit.Mates->First + 1 : 0);
            }

            PutIn(head, "{MostMates}", std::to_string(most));
            PutIn(head, "{MostMates}", std::to_string(most));
            PutIn(head, "{SharedRating}", std::format("{}.0", SharedRating));
        }

        return head;
    }
}

std::string MCGivenOrdersOf(int32_t unit)
{
    return std::format("Unit{}Given", unit);
}

std::string MCClosedBayOf(int32_t part)
{
    return std::format("OrdersBayClosed_{}", part);
}

std::string MCTimesToldOf(int32_t unit)
{
    return std::format("Unit{}Told", unit);
}

std::optional<MCOrdersTold> MCOrdersTold::Of(const std::vector<MCScriptUnitOrders>& units)
{
    MCOrdersTold told;

    for (const MCScriptUnitOrders& unit : units)
    {
        // Its lists, one after another, with an end after each.
        size_t orders = unit.Orders.size() + 1;

        for (const MCScriptGivenOrders& given : unit.Given)
        {
            orders += given.Orders.size() + 1;
        }

        told.Units = (std::max)(told.Units, unit.Number + 1);
        told.Orders = (std::max)(told.Orders, static_cast<int32_t>(orders) + 1);
    }

    // From -ParamLimit to ParamLimit.
    constexpr int64_t Numbers = int64_t{2} * MCScriptEvents::ParamLimit + 1;
    return !units.empty() && int64_t{told.Units} * told.Orders <= Numbers ? std::optional(told) : std::nullopt;
}

std::string MCOrdersTold::Message() const
{
    // The switch has already gone by the code.
    return std::format("MsgCode = (MsgParams + {0}) / {1}; {2}[MsgCode] = (MsgParams + {0}) MOD {1}; "
                       "{3}[MsgCode] = gettime;",
                       MCScriptEvents::ParamLimit, Orders, OrderName, SinceName);
}

bool MCOrdersWithdraw(const MCScriptUnitOrders& unit)
{
    return Withdraws(unit.Orders) ||
           std::ranges::any_of(unit.Given, [](const MCScriptGivenOrders& given) { return Withdraws(given.Orders); });
}

std::string MCOrdersScript(const std::vector<MCScriptUnitOrders>& units, const std::vector<MCScriptPlace>& waysOut,
                           const std::optional<MCOrdersTold>& told)
{
    MCScriptText text;
    text.Line(0, HeadOf(units, waysOut, told));
    const bool seekBothWays = SeekBothWays(units);

    for (const MCScriptUnitOrders& unit : units)
    {
        text.Line(0, "//----------------------------------------------------------------------------------------");
        text.Line(0, std::format("//  {}", MCInScriptComment(unit.Name)));
        text.Line(0, "//----------------------------------------------------------------------------------------");
        text.Line(0, std::format("function Unit{};", unit.Number));
        text.Line(0, "");
        text.Line(1, "code");
        text.Line(0, "");

        // Its own orders and each list an event gives it, one after another, with an end between them.
        const std::vector<const std::vector<MCScriptOrder>*> lists = ListsOf(unit);
        std::vector<size_t> firsts = {1};

        for (const std::vector<MCScriptOrder>* list : lists)
        {
            firsts.push_back(firsts.back() + list->size() + 1);
        }

        if (SeeksUnit(unit) || unit.Mates.has_value())
        {
            text.Line(2, "PreferNone;");
            text.Line(0, "");
        }

        WriteGiven(text, unit, firsts, told.has_value());
        WriteRepairs(text, unit, lists);
        WriteFocusFire(text, unit, lists);
        text.Line(2, "switch (Order)");
        MCOrderWriter writer(text, unit, seekBothWays);

        for (size_t place = 0; place < lists.size(); place++)
        {
            size_t number = firsts[place];

            for (const MCScriptOrder& order : *lists[place])
            {
                writer.Write(order, number++, firsts[place]);
            }

            if (place + 1 < lists.size())
            {
                writer.WriteEnd(number, lists[place]->back());
            }
        }

        // The last list's end.
        const size_t end = firsts.back() - 1;
        text.Line(2, "endswitch;");
        text.Line(0, "");
        text.Line(2, std::format("if (Order >= {}) then", end));
        writer.WriteAfterLast(3, lists.back()->back());
        text.Line(2, "endif;");
        text.Line(0, "");
        text.Line(0, "endfunction;");
        text.Line(0, "");
    }

    text.Line(0, Body);

    if (std::ranges::any_of(units, NamesJoiningUnit))
    {
        // The units have their turn before the mission's script has its first.
        text.Line(1, std::format("if ({} == 0) then", MCJoiningUnitsName));

        for (const std::string& line : MCFindJoiningUnits())
        {
            text.Line(2, line);
        }

        text.Line(1, "endif;");
        text.Line(0, "");
    }

    text.Line(1, "switch (UnitNumber)");

    for (const MCScriptUnitOrders& unit : units)
    {
        text.Line(2, std::format("case {}:", unit.Number));
        text.Line(3, std::format("Unit{};", unit.Number));
        text.Line(3, "endcase;");
    }

    text.Line(1, "endswitch;");
    text.Line(0, "");
    text.Line(1, "if (Over) then");
    text.Line(2, "NextOrder;");

    if (told.has_value())
    {
        // What ended it may not be so any more once the unit begins the next, mended first.
        text.Line(2, TellsOrder(*told));
    }

    text.Line(1, "endif;");
    text.Line(0, "");
    text.Line(1, "return(1);");
    text.Line(0, "endmodule.");
    return std::move(text).Text();
}
