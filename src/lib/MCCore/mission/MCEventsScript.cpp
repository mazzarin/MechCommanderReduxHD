#include "stdafx.h"
#include "mission/MCEventsScript.h"

#include "mission/MCOrdersScript.h"
#include "network/MCMapUnits.h"
#include "network/MCScriptEvents.h"

#include <algorithm>
#include <format>
#include <set>
#include <utility>

namespace
{
    // Where an event is (its Stage): waiting for its "when", after that part of its "do" (from 1), or one of these.
    /// <summary>It happened, or was stopped, and waits for its "when" to be untrue before it can happen.</summary>
    constexpr int32_t WaitsForUntrue = -1;
    constexpr int32_t IsOver = -2;
    /// <summary>The part of an event that says its "only if" stopped it; the first of its "do".</summary>
    constexpr int32_t StoppedPart = 0;
    constexpr int32_t FirstPart = 1;
    /// <summary>Which of those two an event with an "only if" does next (its Judged): not known, as its "when" is untrue.</summary>
    constexpr int32_t NotJudged = -1;
    /// <summary>
    /// How long an event that can happen again rests before it does, in seconds: units on the edge of an area would have
    /// the host send a message every time the script runs. Whether its "when" was untrue since is looked at meanwhile.
    /// </summary>
    constexpr int32_t RestSeconds = 1;
    /// <summary>The warning of a strike, in seconds (the campaign's scripts').</summary>
    constexpr int32_t StrikeWarning = 3;
    constexpr int32_t Percent = 100;

    std::string ScriptFlag(bool value)
    {
        return value ? "TRUE" : "FALSE";
    }

    /// <summary>The name of a team's force, and of the variable that counts its objectives.</summary>
    std::string_view ForceOf(int32_t team)
    {
        return team == 0 ? MCScriptForces::Player : MCScriptForces::Clan;
    }

    std::string_view VictoryOf(int32_t team)
    {
        return team == 0 ? "VictoryLevel" : "ClanVictoryLevel";
    }

    std::string HeldName(size_t place)
    {
        return std::format("Held{}", place + 1);
    }

    /// <summary>Adds the buildings among <paramref name="parts"/> to <paramref name="held"/>, each once.</summary>
    void AddHeld(const std::vector<int32_t>& parts, std::vector<int32_t>& held)
    {
        for (const int32_t part : parts)
        {
            if (part != 0 && !std::ranges::contains(held, part))
            {
                held.push_back(part);
            }
        }
    }

    /// <summary>Adds the buildings whose capture <paramref name="asks"/> ask about to <paramref name="held"/>.</summary>
    void AddHeld(const std::vector<MCScriptAsk>& asks, std::vector<int32_t>& held)
    {
        for (const MCScriptAsk& ask : asks)
        {
            if (ask.Ask == MCEventAsk::Captured)
            {
                AddHeld(ask.Parts, held);
            }

            AddHeld(ask.Among, held);
        }
    }

    /// <summary>What a match's script keeps of a building that was captured and that an event then gave to no side.</summary>
    constexpr int32_t HeldByNone = 99;

    /// <summary>How deep the "any of" in <paramref name="asks"/> go: each keeps an answer of its own.</summary>
    int32_t AnyDepth(const std::vector<MCScriptAsk>& asks)
    {
        int32_t deepest = 0;

        for (const MCScriptAsk& ask : asks)
        {
            deepest = (std::max)(deepest, AnyDepth(ask.Among) + (ask.Ask == MCEventAsk::AnyOf ? 1 : 0));
        }

        return deepest;
    }

    std::string AnyName(int32_t depth)
    {
        return std::format("Any{}", depth);
    }

    /// <summary>The variable that says an event won the objective at <paramref name="place"/>, which waits.</summary>
    std::string WonName(size_t place)
    {
        return std::format("Objective_{}_Won", place);
    }

    /// <summary>
    /// Whether what an event won counts only once the objective above the one at <paramref name="place"/> is decided.
    /// </summary>
    bool WaitsForPrevious(const std::vector<MCScriptObjective>& objectives, size_t place)
    {
        return place > 0 && place < objectives.size() && objectives[place].AfterPrevious;
    }

    /// <summary>The function that gives the successes that waited, each once the objective above it is decided.</summary>
    constexpr std::string_view GiveWaitingName = "GiveWaitingObjectives";

    /// <summary>That the objective at <paramref name="place"/> has a success which waited and counts now.</summary>
    std::string CanBeGiven(size_t place)
    {
        return std::format("({}) AND (Objective_{}_Decided) AND (checkObjectiveStatus({}) == INCOMPLETE)",
                           WonName(place), place - 1, place);
    }

    /// <summary>A mission's facts as an event's functions need them.</summary>
    struct MCEventFacts
    {
        const std::vector<MCScriptObjective>& Objectives;
        const std::vector<int32_t>& Held;
        bool IsMatch = false;
        /// <summary>Whether an event may win an objective that waits for the one above it.</summary>
        bool HasWaiting = false;
    };

    /// <summary>Whether an event can wait for its "when" again: it may happen again, or be stopped by its "only if".</summary>
    bool CanWaitAgain(const MCScriptEvent& event)
    {
        return event.Again || !event.OnlyIf.empty();
    }

    /// <summary>The function that asks an event's conditions, in order, and keeps the number of the first untrue one.</summary>
    class MCAskWriter
    {
    public:
        MCAskWriter(MCScriptText& text, const MCEventFacts& facts) : _text(text), _facts(facts) {}

        void Write(std::string_view name, std::string_view unmet, const std::vector<MCScriptAsk>& asks)
        {
            _text.Line(0, std::format("function {} : boolean;", name));
            _text.Line();
            _text.Line(1, "var");
            _text.Line(2, "boolean Met;");

            for (int32_t depth = 1; depth <= AnyDepth(asks); depth++)
            {
                _text.Line(2, std::format("boolean {};", AnyName(depth)));
            }

            _text.Line(2, "integer Count;");
            _text.Line(2, "real[3] Place;");
            _text.Line();
            _text.Line(1, "code");

            for (size_t i = 0; i < asks.size(); i++)
            {
                Ask(asks[i]);
                _text.Line(2, "if (NOT Met) then");
                _text.Line(3, std::format("{} = {};", unmet, i + 1));
                _text.Line(3, "return(FALSE);");
                _text.Line(2, "endif;");
            }

            _text.Line(2, std::format("{} = 0;", unmet));
            _text.Line(2, "return(TRUE);");
            _text.Line();
            _text.Line(0, "endfunction;");
            _text.Line();
        }

    private:
        /// <summary>The "any of" being asked: 0 out of any, 1 in one, 2 in one in it.</summary>
        int32_t _depth = 0;

        void Met(std::string_view expression) { _text.Line(2, std::format("Met = ({});", expression)); }

        /// <summary>
        /// Counts the ones of <paramref name="parts"/> for which <paramref name="test"/>, of a part as a script names it, is
        /// true.
        /// </summary>
        template <typename Test> void Count(const std::vector<int32_t>& parts, Test&& test)
        {
            _text.Line(2, "Count = 0;");

            for (const int32_t part : parts)
            {
                if (part != 0)
                {
                    _text.Line(2, std::format("if ({}) then", test(MCPartInScript(part))));
                    _text.Line(3, "Count = Count + 1;");
                    _text.Line(2, "endif;");
                }
            }
        }

        /// <summary>The number asked for: all of <paramref name="parts"/> for 0.</summary>
        static int32_t Wanted(int32_t number, const std::vector<int32_t>& parts)
        {
            return number > 0 ? number : static_cast<int32_t>(parts.size());
        }

        void Captured(const MCScriptAsk& ask)
        {
            const int32_t part = ask.Parts.empty() ? 0 : ask.Parts.front();
            const bool isAny = ask.Side == MCAnySide;

            if (part == 0)
            {
                Met("FALSE");
            }
            else if (_facts.IsMatch)
            {
                // A capture is known to the host's game alone: its side is sent to every game (Checks).
                const auto found = std::ranges::find(_facts.Held, part);
                const std::string held = HeldName(static_cast<size_t>(found - _facts.Held.begin()));
                Met(isAny ? std::format("{} <> 0", held) : std::format("{} == {}", held, ask.Side));
            }
            else if (isAny)
            {
                Met(std::format("isCaptured({}) == 1", part));
            }
            else
            {
                // The player and the allies are of one side: only the commander it has of the unit that captured it tells
                // them apart.
                constexpr int32_t PlayersSide = 1;
                constexpr int32_t AlliesCommander = 2;
                const bool byAllies = ask.Side == MCAlliedCaptors;
                const int32_t side = byAllies ? PlayersSide : ask.Side;
                const std::string by = side == PlayersSide ? std::format(" AND (objectCommander({}) {} {})", part,
                                                                         byAllies ? "==" : "<>", AlliesCommander)
                                                           : "";
                Met(std::format("(isCaptured({0}) == 1) AND (objectSide({0}) == {1}){2}", part, side, by));
            }
        }

        void Near(const MCScriptAsk& ask)
        {
            // Of a force, the game's own word for all of its units is -1.
            constexpr int32_t WholeForce = -1;
            _text.Line(2, std::format("Place[0] = {}.0;", ask.At.X));
            _text.Line(2, std::format("Place[1] = {}.0;", ask.At.Y));
            _text.Line(2, "Place[2] = 0.0;");

            if (!ask.Who.Force.empty())
            {
                const auto inArea = [&ask](int32_t number)
                { return std::format("inArea({}, Place, {}.0, {})", ask.Who.Force, ask.Within, number); };
                // The whole of a force that has yet to come in is near any place, as the game counts it: one must be there.
                Met(ask.Number > 0 ? inArea(ask.Number) : std::format("({}) AND ({})", inArea(WholeForce), inArea(1)));
                return;
            }

            // A unit that withdrew is still where it left the map.
            Count(ask.Who.Parts, [&ask](const std::string& part)
                  { return std::format("(inArea({0}, Place, {1}.0, 1)) AND (NOT Withdrew({0}))", part, ask.Within); });
            // Of a side without units too, one must be there.
            Met(std::format("Count >= {}", (std::max)(Wanted(ask.Number, ask.Who.Parts), 1)));
        }

        void UnitsLeft(const MCScriptAsk& ask)
        {
            if (!ask.Who.Force.empty())
            {
                Met(std::format("UnitsLeft({}) <= {}", ask.Who.Force, ask.Number));
                return;
            }

            Count(ask.Who.Parts, [](const std::string& part) { return std::format("UnitLeft({})", part); });
            Met(std::format("Count <= {}", ask.Number));
        }

        void Fighting(const MCScriptAsk& ask)
        {
            // A unit that is destroyed or withdrew keeps the target it had last.
            Count(ask.Who.Parts,
                  [](const std::string& part)
                  {
                      return std::format("(getTarget({0}) > 0) AND (NOT isDeadorFled({0})) AND (NOT Withdrew({0}))",
                                         part);
                  });
            Met(std::format("Count >= {}", (std::max)(Wanted(ask.Number, ask.Who.Parts), 1)));
        }

        void AnyOf(const MCScriptAsk& ask)
        {
            const std::string any = AnyName(++_depth);
            _text.Line(2, std::format("{} = FALSE;", any));

            for (const MCScriptAsk& one : ask.Among)
            {
                Ask(one);
                _text.Line(2, "if (Met) then");
                _text.Line(3, std::format("{} = TRUE;", any));
                _text.Line(2, "endif;");
            }

            _depth--;
            Met(any);
        }

        void Ask(const MCScriptAsk& ask)
        {
            switch (ask.Ask)
            {
                case MCEventAsk::Time:
                    Met(std::format("gametime >= {}.0", ask.Seconds));
                    break;
                case MCEventAsk::TimeLeft:
                    // Less than none is no time limit.
                    Met(std::format("(getTimeLeft >= 0.0) AND (getTimeLeft <= {}.0)", ask.Seconds));
                    break;
                case MCEventAsk::Captured:
                    Captured(ask);
                    break;
                case MCEventAsk::Destroyed:
                {
                    Count(ask.Parts, [](const std::string& part) { return std::format("isDeadorFled({})", part); });
                    Met(std::format("Count >= {}", Wanted(ask.Number, ask.Parts)));
                    break;
                }
                case MCEventAsk::Damaged:
                {
                    const int32_t part = ask.Parts.empty() ? 0 : ask.Parts.front();
                    // getObjectDamage doesn't know what share of a gate its damage is; getUnitStatus does.
                    const std::string damaged =
                        ask.IsGate ? std::format("getUnitStatus({}) <= {}.0", part, Percent - ask.Number)
                                   : std::format("getObjectDamage({}) >= {}", part, ask.Number);
                    Met(part == 0 ? "FALSE" : std::format("({}) OR (isDeadorFled({}))", damaged, part));
                    break;
                }
                case MCEventAsk::Near:
                    Near(ask);
                    break;
                case MCEventAsk::UnitsLeft:
                    UnitsLeft(ask);
                    break;
                case MCEventAsk::Fighting:
                    Fighting(ask);
                    break;
                case MCEventAsk::After:
                {
                    const auto place = static_cast<size_t>(ask.Number);
                    Met(std::format("({} > 0) AND (gametime >= {} + {}.0)",
                                    MCEventsScript::VariableOf(place, MCEventCount::Times),
                                    MCEventsScript::VariableOf(place, "Began"), ask.Seconds));
                    break;
                }
                case MCEventAsk::Objective:
                    Met(std::format("checkObjectiveStatus({}) == {}", ask.Number, ask.IsDone ? "SUCCESS" : "FAILED"));
                    break;
                case MCEventAsk::Chance:
                    Met(std::format("random({}) < {}", Percent, ask.Number));
                    break;
                case MCEventAsk::AnyOf:
                    AnyOf(ask);
                    break;
                case MCEventAsk::Not:
                {
                    if (ask.Among.empty())
                    {
                        Met("FALSE");
                        break;
                    }

                    Ask(ask.Among.front());
                    Met("NOT Met");
                    break;
                }
            }
        }

        MCScriptText& _text;
        const MCEventFacts& _facts;
    };

    /// <summary>The function that does an event's things: a case for each part of them, between its waits.</summary>
    class MCActWriter
    {
    public:
        MCActWriter(MCScriptText& text, const MCEventFacts& facts) : _text(text), _facts(facts) {}

        /// <summary>Wins or loses the objective at <paramref name="place"/>, unless it is decided: that stays so.</summary>
        void Decide(size_t place, bool isWon, int32_t level)
        {
            const MCScriptObjective& objective = _facts.Objectives[place];
            _text.Line(level, std::format("if (checkObjectiveStatus({}) == INCOMPLETE) then", place));
            _text.Line(level + 1, std::format("setObjectiveStatus({}, {});", place, isWon ? "SUCCESS" : "FAILED"));
            _text.Line(level + 1, std::format("Objective_{}_Decided = TRUE;", place));

            if (isWon && objective.IsPrimary)
            {
                _text.Line(level + 1, std::format("{0} = {0} + 1;", VictoryOf(objective.Team)));
            }

            if (_facts.IsMatch)
            {
                _text.Line(level + 1, std::format("if (getHomeTeam == {}) then", ForceOf(objective.Team)));
            }

            const int32_t inTeam = level + (_facts.IsMatch ? 2 : 1);

            if (isWon)
            {
                _text.Line(inTeam, "playBetty(BETTY_OBJECTIVE_COMPLETE);");
                // The last one's music is the victory's.
                _text.Line(inTeam, std::format("if ({}) then", NotWonYet()));
                _text.Line(inTeam + 1, "playDigitalMusic(OBJECTIVE_SUCCESS_MUSIC);");
                _text.Line(inTeam, "endif;");
            }
            else
            {
                _text.Line(inTeam, objective.IsPrimary ? "playBetty(BETTY_CANNOT_COMP_OBJ);"
                                                       : "playBetty(BETTY_SECONDARY_FAILED);");

                if (!objective.IsPrimary)
                {
                    _text.Line(inTeam, "playDigitalMusic(OBJECTIVE_FAIL_MUSIC);");
                }
            }

            if (_facts.IsMatch)
            {
                _text.Line(level + 1, "endif;");
            }

            _text.Line(level, "endif;");
        }

        void Write(const MCScriptEvent& event, size_t place)
        {
            const std::string stage = MCEventsScript::VariableOf(place, "Stage");
            _text.Line(0, std::format("function Event{}(integer Part);", place + 1));
            _text.Line();
            _text.Line(1, "var");
            _text.Line(2, "real[3] Place;");
            _text.Line();
            _text.Line(1, "code");
            _text.Line(2, std::format("{} = gametime;", MCEventsScript::VariableOf(place, "At")));
            _text.Line(2, "switch (Part)");

            if (!event.OnlyIf.empty())
            {
                const std::string stops = MCEventsScript::VariableOf(place, MCEventCount::Stops);
                _text.Line(3, std::format("case {}:       // its only if stopped it", StoppedPart));
                _text.Line(4, std::format("{0} = {0} + 1;", stops));
                _text.Line(4, std::format("{} = {};", stage, WaitsForUntrue));
                _text.Line(4, "endcase;");
            }

            const std::string times = MCEventsScript::VariableOf(place, MCEventCount::Times);
            int32_t part = FirstPart;
            _text.Line(3, std::format("case {}:", part));
            _text.Line(4, std::format("{0} = {0} + 1;", times));
            _text.Line(4, std::format("{} = gametime;", MCEventsScript::VariableOf(place, "Began")));

            for (const MCScriptAct& act : event.Do)
            {
                if (act.Act == MCEventAct::Wait)
                {
                    _text.Line(4, std::format("{} = {};", stage, part));
                    _text.Line(4, "endcase;");
                    part++;
                    _text.Line(3, std::format("case {}:", part));
                }
                else
                {
                    Do(act);
                }
            }

            _text.Line(4, std::format("{} = {};", stage, event.Again ? WaitsForUntrue : IsOver));
            _text.Line(4, "endcase;");
            _text.Line(2, "endswitch;");
            _text.Line();
            _text.Line(0, "endfunction;");
            _text.Line();
        }

    private:
        /// <summary>A line for each of <paramref name="act"/>'s parts still on the map.</summary>
        template <typename Call> void Each(const MCScriptAct& act, int32_t level, Call&& call)
        {
            for (const int32_t part : act.Parts)
            {
                if (part != 0)
                {
                    _text.Line(level, call(part));
                }
            }
        }

        /// <summary>What <paramref name="write"/> writes, for one team's players alone where it is for one.</summary>
        template <typename Writer> void ForTeam(int32_t team, Writer&& write)
        {
            const bool isForOne = _facts.IsMatch && team != MCEveryTeam;

            if (isForOne)
            {
                _text.Line(4, std::format("if (getHomeTeam == {}) then", ForceOf(team)));
            }

            write(isForOne ? 5 : 4);

            if (isForOne)
            {
                _text.Line(4, "endif;");
            }
        }

        /// <summary>What <paramref name="write"/> writes, for the host's game alone: it sends what comes of it.</summary>
        template <typename Writer> void OnHost(Writer&& write)
        {
            if (_facts.IsMatch)
            {
                _text.Line(4, "if (isServer) then");
            }

            write(_facts.IsMatch ? 5 : 4);

            if (_facts.IsMatch)
            {
                _text.Line(4, "endif;");
            }
        }

        /// <summary>The map's own strike or earthquake (MCMapStrike), which every game makes.</summary>
        void MapStrike(int32_t kind, const MCScriptPlace& at, int32_t height, int32_t amount)
        {
            _text.Line(4, std::format("callStrikeEx({}, {}, {}.0, {}.0, {}.0, {}, {}.0);", kind, MCMapStrikeTarget,
                                      at.X, at.Y, height, ScriptFlag(false), amount));
        }

        /// <summary>Whether <paramref name="act"/>'s buildings may be captured from now on.</summary>
        void Capture(const MCScriptAct& act)
        {
            for (const int32_t part : act.Parts)
            {
                if (part == 0)
                {
                    continue;
                }

                const std::string set = std::format("setCaptureable({}, {});", part, ScriptFlag(act.IsOn));
                _text.Line(4, std::format("{} = {};", MCEventsScript::RefusedOf(part), act.IsOn ? 0 : 1));

                if (!_facts.IsMatch)
                {
                    _text.Line(4, set);
                    continue;
                }

                // In a match setCaptureable forgets that the building was captured, which an objective asks.
                _text.Line(4, std::format("if (isCaptured({}) == 1) then", part));
                _text.Line(5, set);
                _text.Line(5, std::format("setCaptured({});", part));
                _text.Line(4, "else");
                _text.Line(5, set);
                _text.Line(4, "endif;");
            }
        }

        void Objective(const MCScriptAct& act)
        {
            const auto place = static_cast<size_t>(act.Number);

            if (place >= _facts.Objectives.size())
            {
                return;
            }

            if (act.IsOn && WaitsForPrevious(_facts.Objectives, place))
            {
                // It counts once the one above it is won or lost: now, if that is so already.
                _text.Line(4, std::format("{} = TRUE;", WonName(place)));
            }
            else
            {
                Decide(place, act.IsOn, 4);
            }

            if (_facts.HasWaiting)
            {
                _text.Line(4, std::format("{};", GiveWaitingName));
            }
        }

        /// <summary>That no team has all of its primary objectives, as the script asks it.</summary>
        std::string NotWonYet() const
        {
            const auto primaries = [this](int32_t team)
            {
                return std::ranges::count_if(_facts.Objectives, [team](const MCScriptObjective& objective)
                                             { return objective.IsPrimary && objective.Team == team; });
            };

            const std::string first = std::format("{} < {}", VictoryOf(0), primaries(0));
            return _facts.IsMatch ? std::format("({}) AND ({} < {})", first, VictoryOf(1), primaries(1)) : first;
        }

        void Do(const MCScriptAct& act)
        {
            switch (act.Act)
            {
                case MCEventAct::Wait:
                    break;
                case MCEventAct::Wake:
                    Each(act, 4,
                         [](int32_t part) { return std::format("setObjectActive({}, TRUE);", MCPartInScript(part)); });
                    break;
                case MCEventAct::BringIn:
                    Each(act, 4, [](int32_t part) { return std::format("objectCreate({});", MCPartInScript(part)); });
                    break;
                case MCEventAct::Say:
                    ForTeam(act.Team,
                            [&](int32_t level)
                            {
                                // A script's prints are left out unless it turns them on.
                                std::string said = act.Text;
                                std::ranges::replace(said, '"', '\'');
                                _text.Line(0, "#print_on");
                                _text.Line(level, std::format("print(\"{}\");", MCInScriptComment(said)));
                                _text.Line(0, "#print_off");
                            });
                    break;
                case MCEventAct::Voice:
                    ForTeam(act.Team,
                            [&](int32_t level) { _text.Line(level, std::format("playBetty({});", act.Number)); });
                    break;
                case MCEventAct::Alarm:
                {
                    if (act.IsOn)
                    {
                        _text.Line(4, "GeneralAlarm = TRUE;");
                        _text.Line(4, "PlayPASound = FALSE;");
                    }

                    _text.Line(4, std::format("PlayGASound = {};", ScriptFlag(act.IsOn)));
                    break;
                }
                case MCEventAct::Destroy:
                case MCEventAct::Damage:
                    OnHost(
                        [&](int32_t level)
                        {
                            const int32_t percent = act.Act == MCEventAct::Destroy ? Percent : act.Number;
                            // Below 0 it's an event's own, which damages gates too. 0.9.5 does nothing for that, so
                            // 1998's follows it, which finds nothing left to do in a game that knows the first.
                            Each(act, level, [percent](int32_t part)
                                 { return std::format("setObjectDamage({}, {});", part, -percent); });
                            Each(act, level, [percent](int32_t part)
                                 { return std::format("setObjectDamage({}, {});", part, percent); });
                        });
                    break;
                case MCEventAct::Side:
                {
                    Each(act, 4,
                         [&act](int32_t part) { return std::format("objectChangeSides({}, {});", part, act.Side); });

                    // One captured before is that side's now, as in a solo mission; a gift alone is no capture.
                    for (size_t i = 0; _facts.IsMatch && i < _facts.Held.size(); i++)
                    {
                        if (std::ranges::contains(act.Parts, _facts.Held[i]))
                        {
                            _text.Line(4, std::format("if ({} <> 0) then", HeldName(i)));
                            _text.Line(5, std::format("{} = {};", HeldName(i), act.Side != 0 ? act.Side : HeldByNone));
                            _text.Line(4, "endif;");
                        }
                    }

                    break;
                }
                case MCEventAct::Capture:
                    Capture(act);
                    break;
                case MCEventAct::Gate:
                {
                    constexpr std::array<std::string_view, 3> Calls = {"lockGateOpen", "lockGateClosed",
                                                                       "releaseGateLock"};
                    Each(act, 4, [&act, &Calls](int32_t part)
                         { return std::format("{}({});", Calls[static_cast<size_t>(act.Gate)], part); });
                    break;
                }
                case MCEventAct::Objective:
                    Objective(act);
                    break;
                case MCEventAct::Reveal:
                {
                    _text.Line(4, std::format("Place[0] = {}.0;", act.At.X));
                    _text.Line(4, std::format("Place[1] = {}.0;", act.At.Y));
                    _text.Line(4, "Place[2] = 0.0;");

                    if (!_facts.IsMatch)
                    {
                        // A side by its number, the player's or the enemy's.
                        const int32_t side = act.Team == MCEventForce::Second ? -1 : 1;
                        _text.Line(4, std::format("setRevealed({}, {}.0, Place);", side, act.Within));
                        break;
                    }

                    for (const int32_t team : {0, 1})
                    {
                        // Its teams count from 1.
                        if (act.Team == MCEveryTeam || act.Team == team)
                        {
                            _text.Line(4, std::format("setRevealed({}, {}.0, Place);", team + 1, act.Within));
                        }
                    }

                    break;
                }
                case MCEventAct::Marker:
                    _text.Line(4, std::format("setObjectivePos({}, {}.0, {}.0, 0.0);", act.Number, act.At.X, act.At.Y));
                    break;
                case MCEventAct::Strike:
                    MapStrike(act.IsOn ? MCMapStrike::Large : MCMapStrike::Small, act.At, 0, StrikeWarning);
                    break;
                case MCEventAct::Earthquake:
                    MapStrike(MCMapStrike::Earthquake, act.At, act.Within, act.Number);
                    break;
                case MCEventAct::TrainSpeed:
                    Each(act, 4,
                         [&act](int32_t car) { return std::format("setTrainSpeed({}, {}.0);", car, act.Number); });
                    break;
                case MCEventAct::Orders:
                {
                    Each(act, 4,
                         [&act](int32_t unit) { return std::format("{} = {};", MCGivenOrdersOf(unit), act.Number); });
                    Each(act, 4, [](int32_t unit) { return std::format("{0} = {0} + 1;", MCTimesToldOf(unit)); });
                    break;
                }
            }
        }

        MCScriptText& _text;
        const MCEventFacts& _facts;
    };

    /// <summary>The numbers of what <paramref name="events"/> do <paramref name="kind"/> to, each once.</summary>
    std::set<int32_t> PartsOf(const std::vector<MCScriptEvent>& events, MCEventAct kind)
    {
        std::set<int32_t> parts;

        for (const MCScriptEvent& event : events)
        {
            for (const MCScriptAct& act : event.Do)
            {
                if (act.Act == kind)
                {
                    parts.insert(act.Parts.begin(), act.Parts.end());
                }
            }
        }

        // One that isn't there.
        parts.erase(0);
        return parts;
    }

    /// <summary>Whether <paramref name="asks"/>, or those in them, have one <paramref name="wanted"/> says yes to.</summary>
    template <typename Wanted> bool AnyAsks(const std::vector<MCScriptAsk>& asks, const Wanted& wanted)
    {
        return std::ranges::any_of(asks, [&wanted](const MCScriptAsk& ask)
                                   { return wanted(ask) || AnyAsks(ask.Among, wanted); });
    }

    /// <summary>Whether a unit withdrew: it stays on the map, awake and unharmed, and its pilot alone is marked.</summary>
    constexpr std::string_view WithdrewFunction = R"(function Withdrew(integer Unit) : boolean;

    code
        // 2 is a pilot whose unit has withdrawn.
        return(getWarriorStatus(getPilotId(Unit)) == 2);

endfunction;
)";

    /// <summary>
    /// The units of a force still in play, and whether one unit is: neither destroyed, withdrawn nor yet to come in.
    /// </summary>
    constexpr std::string_view UnitsLeftFunction = R"(function UnitsLeft(integer Unit) : integer;

    var
        integer[9] Tally;

    code
        Tally[OBJECT_STATUS_NORMAL] = 0;
        Tally[OBJECT_STATUS_STARTING_UP] = 0;
        Tally[OBJECT_STATUS_SHUTTING_DOWN] = 0;
        Tally[OBJECT_STATUS_SHUTDOWN] = 0;
        Tally[OBJECT_STATUS_INACTIVE] = 0;
        objectStatusCount(Unit, Tally);
        return(Tally[OBJECT_STATUS_NORMAL] + Tally[OBJECT_STATUS_STARTING_UP] + Tally[OBJECT_STATUS_SHUTTING_DOWN] +
               Tally[OBJECT_STATUS_SHUTDOWN] + Tally[OBJECT_STATUS_INACTIVE]);

endfunction;

function UnitLeft(integer Unit) : boolean;

    var
        real[3] Place;

    code
        // One that has yet to come in counts as awake, but is nowhere.
        if (getObjectActive(Unit) == 1) then
            Place[0] = 0.0;
            Place[1] = 0.0;
            Place[2] = 0.0;
            return((inArea(Unit, Place, 1000000.0, 1)) AND (NOT Withdrew(Unit)));
        endif;
        return(UnitsLeft(Unit) > 0);

endfunction;
)";
}

std::string MCEventsScript::VariableOf(size_t place, std::string_view count)
{
    return std::format("Event{}{}", place + 1, count);
}

std::string MCEventsScript::RefusedOf(int32_t part)
{
    return std::format("Refused_{}", part);
}

MCEventsScript::MCEventsScript(std::vector<MCScriptEvent> events, std::vector<MCScriptObjective> objectives,
                               const std::vector<int32_t>& awaited, bool isMatch)
    : _events(std::move(events)), _objectives(std::move(objectives)), _isMatch(isMatch)
{
    for (const MCScriptEvent& event : _events)
    {
        if (_isMatch)
        {
            AddHeld(event.When, _held);
            AddHeld(event.OnlyIf, _held);
        }

        for (const MCScriptAct& act : event.Do)
        {
            // What refuses a capture has to know of the last one, in the game that becomes the host too.
            if (_isMatch && act.Act == MCEventAct::Capture)
            {
                AddHeld(act.Parts, _held);
            }

            if (const auto place = static_cast<size_t>(act.Number); act.Act == MCEventAct::Objective && act.IsOn &&
                                                                    WaitsForPrevious(_objectives, place) &&
                                                                    !std::ranges::contains(_waiting, place))
            {
                _waiting.push_back(place);
            }
        }
    }

    // A match's objectives and orders ask the host's game what was captured, and the next host's must say the same.
    for (const MCScriptObjective& objective : _objectives)
    {
        if (_isMatch)
        {
            AddHeld(objective.Captures, _held);
        }
    }

    if (_isMatch)
    {
        AddHeld(awaited, _held);
    }

    std::ranges::sort(_waiting);
}

std::vector<MCScriptVariable> MCEventsScript::Variables() const
{
    std::vector<MCScriptVariable> variables;

    for (size_t i = 0; i < _events.size(); i++)
    {
        for (const std::string_view count : {std::string_view("Stage"), MCEventCount::Times, MCEventCount::Stops,
                                             MCEventCount::Why, MCEventCount::Unmet})
        {
            variables.push_back({.Type = "static integer", .Name = VariableOf(i, count), .Start = "0"});
        }

        if (!_events[i].OnlyIf.empty())
        {
            variables.push_back(
                {.Type = "static integer", .Name = VariableOf(i, "Judged"), .Start = std::to_string(NotJudged)});
        }

        variables.push_back({.Type = "static real", .Name = VariableOf(i, "Began"), .Start = "0.0"});
        // Rested, for one that can happen as the mission starts.
        variables.push_back(
            {.Type = "static real", .Name = VariableOf(i, "At"), .Start = std::format("-{}.0", RestSeconds)});
    }

    for (size_t i = 0; i < _held.size(); i++)
    {
        variables.push_back({.Type = "static integer", .Name = HeldName(i), .Start = "0"});
    }

    for (const size_t place : _waiting)
    {
        variables.push_back({.Type = "static boolean", .Name = WonName(place), .Start = "FALSE"});
    }

    if (std::ranges::any_of(_events, [](const MCScriptEvent& event)
                            { return std::ranges::contains(event.Do, MCEventAct::Earthquake, &MCScriptAct::Act); }))
    {
        variables.push_back({.Type = "static integer", .Name = std::string(MCMayQuakeName), .Start = "1"});
    }

    for (const int32_t part : PartsOf(_events, MCEventAct::Capture))
    {
        variables.push_back({.Type = "static integer", .Name = RefusedOf(part), .Start = "0"});
    }

    // The units' own script reads these too.
    for (const int32_t unit : PartsOf(_events, MCEventAct::Orders))
    {
        variables.push_back({.Type = "eternal integer", .Name = MCGivenOrdersOf(unit), .Start = "0"});
        variables.push_back({.Type = "eternal integer", .Name = MCTimesToldOf(unit), .Start = "0"});
    }

    return variables;
}

std::vector<std::string> MCEventsScript::Messages() const
{
    std::vector<std::string> lines;

    if (!_isMatch)
    {
        return lines;
    }

    for (size_t i = 0; i < _held.size(); i++)
    {
        // The host's game has the new side already; the others learn it here, and that it was captured, which an
        // objective asks of the game that becomes the host.
        lines.push_back(std::format("{0} = MsgParams; objectChangeSides({1}, MsgParams); setCaptured({1});",
                                    HeldName(i), _held[i]));
    }

    for (size_t i = 0; i < _events.size(); i++)
    {
        lines.push_back(std::format("Event{}(MsgParams);", i + 1));
    }

    if (!_waiting.empty())
    {
        lines.push_back(std::format("{};", GiveWaitingName));
    }

    return lines;
}

std::string MCEventsScript::Functions() const
{
    MCScriptText text;
    const MCEventFacts facts{
        .Objectives = _objectives, .Held = _held, .IsMatch = _isMatch, .HasWaiting = !_waiting.empty()};

    const auto anyAsks = [this](const auto& wanted)
    {
        return std::ranges::any_of(_events, [&wanted](const MCScriptEvent& event)
                                   { return AnyAsks(event.When, wanted) || AnyAsks(event.OnlyIf, wanted); });
    };

    const bool isAskedOfLeft = anyAsks([](const MCScriptAsk& ask) { return ask.Ask == MCEventAsk::UnitsLeft; });

    if (isAskedOfLeft ||
        anyAsks([](const MCScriptAsk& ask) { return ask.Ask == MCEventAsk::Near || ask.Ask == MCEventAsk::Fighting; }))
    {
        text.Line(0, WithdrewFunction);
    }

    if (isAskedOfLeft)
    {
        text.Line(0, UnitsLeftFunction);
    }

    if (!_waiting.empty())
    {
        text.Line(0, std::format("function {};", GiveWaitingName));
        text.Line();
        text.Line(1, "code");

        for (const size_t place : _waiting)
        {
            text.Line(2, std::format("if ({}) then", CanBeGiven(place)));
            MCActWriter(text, facts).Decide(place, true, 3);
            text.Line(2, "endif;");
        }

        text.Line();
        text.Line(0, "endfunction;");
        text.Line();
    }

    for (size_t i = 0; i < _events.size(); i++)
    {
        const MCScriptEvent& event = _events[i];
        text.Line(0, std::format("// {}: {}", i + 1, MCInScriptComment(event.Name)));
        MCAskWriter asks(text, facts);
        asks.Write(VariableOf(i, "Ready"), VariableOf(i, MCEventCount::Unmet), event.When);

        if (!event.OnlyIf.empty())
        {
            asks.Write(VariableOf(i, "Allowed"), VariableOf(i, MCEventCount::Why), event.OnlyIf);
        }

        MCActWriter(text, facts).Write(event, i);
    }

    return std::move(text).Text();
}

std::string MCEventsScript::Checks(std::span<const int32_t> messages) const
{
    MCScriptText text;

    // A message, and what this game does of it; without one, a solo mission's own call.
    const auto send = [&](int32_t level, size_t event, std::string_view value)
    {
        if (_isMatch)
        {
            text.Line(level, MCScriptEventSend(messages[_held.size() + event], value) + ";");
            text.Line(level, "handleMessage;");
        }
        else
        {
            text.Line(level, std::format("Event{}({});", event + 1, value));
        }
    };

    const int32_t inHost = _isMatch ? 4 : 3;

    if (!_held.empty())
    {
        text.Line(3, "if (isServer) then");

        for (size_t i = 0; i < _held.size(); i++)
        {
            text.Line(4, std::format(
                             "if ((isCaptured({0}) == 1) AND (objectSide({0}) <> {1}) AND (objectSide({0}) <> 0)) then",
                             _held[i], HeldName(i)));
            text.Line(5, MCScriptEventSend(messages[i], std::format("objectSide({})", _held[i])) + ";");
            text.Line(5, "handleMessage;");
            text.Line(4, "endif;");
        }

        text.Line(3, "endif;");
    }

    for (size_t i = 0; i < _events.size(); i++)
    {
        const MCScriptEvent& event = _events[i];
        const std::string stage = VariableOf(i, "Stage");
        const std::string at = VariableOf(i, "At");
        text.Line(3, std::format("// {}", MCInScriptComment(event.Name)));

        if (CanWaitAgain(event))
        {
            text.Line(3, std::format("if ({} == {}) then", stage, WaitsForUntrue));
            text.Line(4, std::format("if (NOT {}) then", VariableOf(i, "Ready")));
            text.Line(5, std::format("{} = 0;", stage));
            text.Line(4, "endif;");
            text.Line(3, "endif;");
        }

        if (_isMatch)
        {
            text.Line(3, "if (isServer) then");
        }

        const std::string isRested = std::format("gametime >= {} + {}.0", at, RestSeconds);

        if (event.OnlyIf.empty())
        {
            text.Line(inHost, event.Again ? std::format("if (({} == 0) AND ({})) then", stage, isRested)
                                          : std::format("if ({} == 0) then", stage));
            text.Line(inHost + 1, std::format("if ({}) then", VariableOf(i, "Ready")));
            send(inHost + 2, i, std::to_string(FirstPart));
            text.Line(inHost + 1, "endif;");
        }
        else
        {
            // Its "only if" is asked as the "when" comes true, even while it rests, and the answer kept till it has: a yes
            // though the "when" is over by then.
            const std::string judged = VariableOf(i, "Judged");
            text.Line(inHost, std::format("if ({} == 0) then", stage));
            text.Line(inHost + 1, std::format("if ({}) then", VariableOf(i, "Ready")));
            text.Line(inHost + 2, std::format("if ({} == {}) then", judged, NotJudged));
            text.Line(inHost + 3, std::format("{} = {};", judged, StoppedPart));
            text.Line(inHost + 3, std::format("if ({}) then", VariableOf(i, "Allowed")));
            text.Line(inHost + 4, std::format("{} = {};", judged, FirstPart));
            text.Line(inHost + 3, "endif;");
            text.Line(inHost + 2, "endif;");
            text.Line(inHost + 1, "else");
            text.Line(inHost + 2, std::format("if ({} == {}) then", judged, StoppedPart));
            text.Line(inHost + 3, std::format("{} = {};", judged, NotJudged));
            text.Line(inHost + 2, "endif;");
            text.Line(inHost + 1, "endif;");
            text.Line(inHost + 1, std::format("if (({} <> {}) AND ({})) then", judged, NotJudged, isRested));
            send(inHost + 2, i, judged);
            text.Line(inHost + 2, std::format("{} = {};", judged, NotJudged));
            text.Line(inHost + 1, "endif;");
        }

        text.Line(inHost, "endif;");
        int32_t part = FirstPart;

        for (const MCScriptAct& act : event.Do)
        {
            if (act.Act == MCEventAct::Wait)
            {
                text.Line(inHost, std::format("if (({} == {}) AND (gametime >= {} + {}.0)) then", stage, part, at,
                                              act.Seconds));
                part++;
                send(inHost + 1, i, std::to_string(part));
                text.Line(inHost, "endif;");
            }
        }

        if (_isMatch)
        {
            text.Line(3, "endif;");
        }

        text.Line();
    }

    return std::move(text).Text();
}

std::string MCEventsScript::GiveWaiting(size_t place, std::span<const int32_t> messages) const
{
    MCScriptText text;

    if (std::ranges::contains(_waiting, place))
    {
        text.Line(3, std::format("if ({}) then", CanBeGiven(place)));

        if (_isMatch)
        {
            // Its message is the last.
            text.Line(4, MCScriptEventSend(messages.back(), "0") + ";");
            text.Line(4, "handleMessage;");
        }
        else
        {
            text.Line(4, std::format("{};", GiveWaitingName));
        }

        text.Line(3, "endif;");
    }

    return std::move(text).Text();
}
