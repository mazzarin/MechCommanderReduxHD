#include "stdafx.h"
#include "mission/MCOrdersScript.h"

#include "mission/MCMissionSource.h"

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
    /// <summary>What a unit sent to destroy another thinks of it, against its other targets (DredKill01's).</summary>
    constexpr int32_t SoughtRating = 99999;
    /// <summary>How long a unit that withdraws goes on before it is told again, in seconds.</summary>
    constexpr int32_t WithdrawAgain = 10;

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
    static real    GoalX;
    static real    GoalY;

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

endfunction;

//----------------------------------------------------------------------------------------
//  An order begins as it would for a unit fresh in the mission.
//----------------------------------------------------------------------------------------
function Begin(boolean Run, integer Tactic, real Engage, boolean Fire);

    code

        Orders.defaultBrainInit;
        SetSpeed(Run);
        SetTactic(Tactic);
        SetEngageRadius(Engage);
        SetDisEngageRadius({DisengageRange});

        if (Fire) then
            MoveAndFireON;
        else
            MoveAndFireOFF;
        endif;

        Orders.initOrders;
        Stage = 1;
        Began = gametime;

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

endfunction;

//----------------------------------------------------------------------------------------
//  Goes after a unit wherever it is, and fights it first.
//----------------------------------------------------------------------------------------
function GoAfter(integer Unit);

    var

        position Place;

    code

        if (Stage == 1) then
            MakeTarget(Unit, {SoughtRating});
            Stage = 2;
        endif;

        if (isDeadOrFled(Unit)) then
            Over = TRUE;
            return;
        endif;

        if (Stage == 2) then
            getObjectPosition(Unit, Place);
            GoalX = Place[0];
            GoalY = Place[1];
            Stage = 3;
        endif;

        if (MoveTo(GoalX, GoalY) <> INCOMPLETE) then
            Stage = 2;              // there: where is it now?
        endif;

endfunction;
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

    /// <summary>One of a unit's orders, written into its function's list of them.</summary>
    class MCOrderWriter
    {
    public:
        MCOrderWriter(MCScriptText& text, const MCScriptUnitOrders& unit) : _text(text), _unit(unit) {}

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

            _text.Line(4, "if (Stage == 0) then");
            _text.Line(5, std::format("Begin({}, {}, {}.0, {});", Flag(order.Run), order.Tactic, order.Engage,
                                      Flag(order.MoveAndFire)));
            _text.Line(4, "endif;");

            if (order.Delay > 0)
            {
                // The first order's is from the mission's start, as a unit's with that order alone.
                _text.Line(4, number > 1 ? std::format("if (gametime - Began < {}.0) then", order.Delay)
                                         : std::format("if ((gametime < {0}.0) OR (Again AND (gametime - Began < "
                                                       "{0}.0))) then",
                                                       order.Delay));
                _text.Line(5, "Result = Attack;");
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

        /// <summary>Writes what the unit does past the last order of a list with another after it.</summary>
        void WriteEnd(size_t number)
        {
            _text.Line(3, std::format("case {}:", number));
            _text.Line(4, "Result = Attack;        // after the last one");
            _text.Line(4, "endcase;");
        }

    private:
        /// <summary>Over once <paramref name="call"/> says the order is no longer under way.</summary>
        void OverAfter(int32_t level, std::string_view call)
        {
            _text.Line(level, std::format("Result = {};", call));
            _text.Line(level, "Over = (Result <> INCOMPLETE);");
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
            _text.Line(level + 1, "if (Stage == 1) then");
            _text.Line(level + 2, std::format("if (MoveTo({}.0, {}.0) <> INCOMPLETE) then", order.Path.at(0).X,
                                              order.Path.at(0).Y));
            _text.Line(level + 3, "Stage = 2;");
            _text.Line(level + 2, "endif;");
            _text.Line(level + 1, "else");
            _text.Line(level + 2, std::format("Result = AttackObject({}, FALSE, TRUE);", order.Target));
            _text.Line(level + 1, "endif;");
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

        void Withdraw(int32_t level)
        {
            _text.Line(level, std::format("if ((Stage == 1) OR (gametime - GoalX > {}.0)) then", WithdrawAgain));
            _text.Line(level + 1, "Result = Withdraw;");
            _text.Line(level + 1, "GoalX = gametime;       // when it was told");
            _text.Line(level + 1, "Stage = 2;");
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
                    _text.Line(level, "Result = Attack;");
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
                    _text.Line(level, std::format("GoAfter({});", order.Target));
                    break;
                case MCUnitOrder::Ambush:
                    Ambush(level);
                    break;
                case MCUnitOrder::Escort:
                    OverAfter(level, std::format("Escort({}, {}.0)", order.Target,
                                                 MCEscortDirection::Degrees(order.Direction)));
                    break;
                case MCUnitOrder::None:
                    Nothing(level);
                    break;
                case MCUnitOrder::Withdraw:
                    Withdraw(level);
                    break;
                case MCUnitOrder::StartOver:
                    break;
            }
        }

        void Until(const MCScriptOrder& order)
        {
            const auto over = [this](const std::string& when)
            {
                _text.Line(4, std::format("if ({}) then", when));
                _text.Line(5, "Over = TRUE;");
                _text.Line(4, "endif;");
            };

            if (order.UntilSeconds > 0)
            {
                over(std::format("gametime - Began >= {}.0", order.UntilSeconds));
            }

            if (order.UntilHit)
            {
                over("beenHit");
            }

            if (order.UntilEnemyWithin > 0)
            {
                over(EnemyWithin(order.UntilEnemyWithin));
            }

            if (order.UntilDamagedTo > 0)
            {
                over(std::format("getUnitStatus(CUR_OBJECT_ID) <= {}.0", order.UntilDamagedTo));
            }

            if (order.UntilDestroyed != 0)
            {
                over(std::format("isDeadOrFled({})", order.UntilDestroyed));
            }

            if (order.UntilCaptured != 0)
            {
                over(std::format("isCaptured({}) > 0", order.UntilCaptured));
            }
        }

        MCScriptText& _text;
        const MCScriptUnitOrders& _unit;
    };

    /// <summary>
    /// Has a unit an event has just given orders let go of what it is doing and begin them; each of its lists' first
    /// orders are <paramref name="firsts"/>, its own first.
    /// </summary>
    void WriteGiven(MCScriptText& text, const MCScriptUnitOrders& unit, const std::vector<size_t>& firsts)
    {
        if (unit.Given.empty())
        {
            return;
        }

        const std::string told = MCTimesToldOf(unit.Number);
        text.Line(2, std::format("if (Told <> {}) then", told));
        text.Line(3, std::format("Told = {};", told));
        text.Line(3, "NextOrder;");
        text.Line(0, "");
        text.Line(3, std::format("switch ({})", MCGivenOrdersOf(unit.Number)));

        for (size_t i = 0; i < unit.Given.size(); i++)
        {
            text.Line(4, std::format("case {}:", unit.Given[i].Number));
            text.Line(5, std::format("Order = {};", firsts[i + 1]));
            text.Line(5, "endcase;");
        }

        text.Line(3, "endswitch;");
        text.Line(2, "endif;");
        text.Line(0, "");
    }
}

std::string MCGivenOrdersOf(int32_t unit)
{
    return std::format("Unit{}Given", unit);
}

std::string MCTimesToldOf(int32_t unit)
{
    return std::format("Unit{}Told", unit);
}

std::string MCOrdersScript(const std::vector<MCScriptUnitOrders>& units)
{
    MCScriptText text;
    std::string head = std::string(MCOrdersScriptMark) + std::string(Head);

    for (const auto& [name, value] : {std::pair<std::string_view, int32_t>{"{DisengageRange}", DisengageRange},
                                      std::pair<std::string_view, int32_t>{"{SoughtRating}", SoughtRating}})
    {
        const size_t at = head.find(name);
        head.replace(at, name.size(), std::format("{}.0", value));
    }

    text.Line(0, head);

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
        std::vector<const std::vector<MCScriptOrder>*> lists = {&unit.Orders};
        std::ranges::transform(unit.Given, std::back_inserter(lists),
                               [](const MCScriptGivenOrders& given) { return &given.Orders; });
        std::vector<size_t> firsts = {1};

        for (const std::vector<MCScriptOrder>* list : lists)
        {
            firsts.push_back(firsts.back() + list->size() + 1);
        }

        WriteGiven(text, unit, firsts);
        text.Line(2, "switch (Order)");
        MCOrderWriter writer(text, unit);

        for (size_t place = 0; place < lists.size(); place++)
        {
            size_t number = firsts[place];

            for (const MCScriptOrder& order : *lists[place])
            {
                writer.Write(order, number++, firsts[place]);
            }

            if (place + 1 < lists.size())
            {
                writer.WriteEnd(number);
            }
        }

        // The last list's end.
        const size_t end = firsts.back() - 1;
        text.Line(2, "endswitch;");
        text.Line(0, "");
        text.Line(2, std::format("if (Order >= {}) then", end));
        text.Line(3, "Result = Attack;            // after the last one");
        text.Line(2, "endif;");
        text.Line(0, "");
        text.Line(0, "endfunction;");
        text.Line(0, "");
    }

    text.Line(0, Body);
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
    text.Line(1, "endif;");
    text.Line(0, "");
    text.Line(1, "return(1);");
    text.Line(0, "endmodule.");
    return std::move(text).Text();
}
