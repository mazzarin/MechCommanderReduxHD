#include "stdafx.h"
#include "MCTest.h"
#include "TestGame.h"
#include "MCMissionModules.h"
#include "fakes/MCMemoryFileSource.h"
#include "lib/MCFatal.h"
#include "main/MCGameContext.h"
#include "main/MCGamePaths.h"
#include "mission/MCScriptCheck.h"

// The check of a mission's scripts before it's played (mission/MCScriptCheck.h) says what its load stops at: each case
// here is loaded too, as the scenario loads it, and the two agree.

namespace
{
    constexpr std::string_view Mission = "probe";
    /// <summary>
    /// A mission with a library, its script, a pilot of the player's stand-in and two of its own, one no part has.
    /// </summary>
    constexpr std::string_view MissionText = "FITini\r\n\r\n"
                                             "[ABLibraries]\r\nst Library0 = \"tools\"\r\n\r\n"
                                             "[Script]\r\nst ScenarioScript = \"probe\"\r\n\r\n"
                                             "[Warriors]\r\nul NumWarriors = 3\r\n\r\n"
                                             "[Warrior1]\r\nst Brain = \"players\"\r\n\r\n"
                                             "[Warrior2]\r\nst Brain = \"Guard\"\r\n\r\n"
                                             "[Warrior3]\r\nst Brain = \"unused\"\r\n\r\n"
                                             "[Parts]\r\nul NumParts = 2\r\n\r\n"
                                             "[Part1]\r\nb PlayerPart = TRUE\r\nul Pilot = 1\r\n\r\n"
                                             "[Part2]\r\nul Pilot = 2\r\n\r\n"
                                             "FITend\r\n";
    constexpr std::string_view MissionFile = "data\\missions\\probe.fit";
    constexpr std::string_view Library = "data\\missions\\tools.abx";
    constexpr std::string_view Script = "data\\missions\\probe.abl";
    constexpr std::string_view Included = "data\\missions\\probe_own.abi";
    constexpr std::string_view PlayersScript = "data\\missions\\warriors\\pbrain.abl";
    constexpr std::string_view GuardsScript = "data\\missions\\warriors\\guard.abl";

    /// <summary>What a script's compile ends the game with, as the test's hook throws it.</summary>
    struct MCStopped
    {
        std::string Report;
    };

    /// <summary>The probe mission's files in memory, right to start with.</summary>
    class MCProbeMission
    {
    public:
        MCProbeMission() : _Files(_Scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>()))
        {
            Put(MissionFile, MissionText);
            Put(Library, "library Tools;\r\nfunction Twice (integer n) : integer;\r\ncode\r\n    return(n * 2);\r\n"
                         "endfunction;\r\ncode\r\nendlibrary.\r\n");
            Put(Script,
                "module Probe : integer;\r\nvar\r\n    eternal boolean Flag1;\r\n#include_ \"probe_own.abi\"\r\n"
                "code\r\n    OwnPass;\r\n    return(Tools.Twice(1));\r\nendmodule.\r\n");
            Put(Included, "function OwnPass;\r\ncode\r\n    Flag1 = TRUE;\r\nendfunction;\r\n");
            Put(PlayersScript, Unit("PBrain"));
            Put(GuardsScript, Unit("Guard"));
        }

        MCProbeMission(const MCProbeMission&) = delete;
        MCProbeMission& operator=(const MCProbeMission&) = delete;

        ~MCProbeMission() { WarriorPath = _UnitsFolder; }

        void Put(std::string_view gamePath, std::string_view text) { _Files.AddFile(gamePath, text); }
        void Remove(std::string_view gamePath) { _Files.RemoveSave(gamePath); }

        /// <summary>A unit's script named <paramref name="name"/>.</summary>
        static std::string Unit(std::string_view name)
        {
            return std::format(
                "module {} : integer;\r\ncode\r\n    if (Flag1) then\r\n        return(1);\r\n    endif;\r\n"
                "    return(0);\r\nendmodule.\r\n",
                name);
        }

        /// <summary>What the check says of a start as <paramref name="start"/>.</summary>
        std::string Says(MCMissionStart start = MCMissionStart::Mission) const
        {
            const std::optional<MCScriptFault> fault = MCCheckMissionScripts(Mission, start);
            // The load stops where the check says it does, and only there.
            CHECK_EQ(Loads(start), !fault.has_value());
            return fault.has_value() ? MCScriptFaultText("Its script", *fault) : std::string();
        }

        /// <summary>The scripts of the mission's own units, by their pilots' numbers and by their parts.</summary>
        std::vector<std::string_view> ByPilot{GuardsScript};
        std::vector<std::string_view> ByPart{GuardsScript};

    private:
        /// <summary>Whether the mission's scripts load, as MCScenario's LoadScript and LoadWarriors load a start's.</summary>
        bool Loads(MCMissionStart start) const
        {
            std::vector<std::string_view> units{PlayersScript};

            if (start == MCMissionStart::Mission)
            {
                units.insert(units.begin(), ByPilot.begin(), ByPilot.end());
            }
            else if (start == MCMissionStart::MatchWithUnits)
            {
                units.insert(units.end(), ByPart.begin(), ByPart.end());
            }

            const std::function<void(std::string_view)> hook =
                std::exchange(MCFatalHook, [](std::string_view report) { throw MCStopped{std::string(report)}; });
            bool loads = true;
            AblInit();

            try
            {
                loads = AblLoadLibrary(Library) == 0 && AblPreProcess(Script) >= 0;

                for (const std::string_view unit : units)
                {
                    // A unit's that isn't there is passed over.
                    if (loads)
                    {
                        AblPreProcess(unit);
                    }
                }
            }
            catch (const MCStopped& stopped)
            {
                CHECK(stopped.Report.contains("SYNTAX ERROR"));
                loads = false;
            }

            AblClose();
            MCFatalHook = hook;
            return loads;
        }

        /// <summary>As SYSTEM.CFG has it, which only the game's boot reads.</summary>
        const std::string _UnitsFolder = std::exchange(WarriorPath, "data\\missions\\warriors\\");
        MCTestContextScope _Scope;
        MCMemoryFileSource& _Files;
    };
}

TEST_CASE("mission scripts: the check says the file, the line and the mistake that would stop the load")
{
    MCProbeMission mission;
    CHECK_EQ(mission.Says(), "");
    const auto withText = [&mission](std::string_view path, std::string_view text)
    {
        const MCTest::Scope scope{std::string(path)};
        mission.Put(path, text);
        return mission.Says();
    };

    CHECK_EQ(withText(Included, "function OwnPass;\r\ncode\r\n    Flag2 = TRUE;\r\nendfunction;\r\n"),
             "Its script probe_own.abi has a mistake on line 3: undefined identifier.");
    mission.Remove(Included);
    CHECK_EQ(mission.Says(), "Its script probe.abl has a mistake on line 4: the file it includes is missing.");
    mission.Put(Included, "function OwnPass;\r\ncode\r\nendfunction;\r\n");
    CHECK_EQ(mission.Says(), "");

    const std::string guard = MCProbeMission::Unit("Guard");
    CHECK_EQ(withText(GuardsScript, "module Guard : integer;\r\ncode\r\n    return(Fleg1);\r\nendmodule.\r\n"),
             "Its script guard.abl has a mistake on line 3: undefined identifier.");
    // Its units' scripts load only with them: a match whose map has none plays on.
    CHECK_EQ(mission.Says(MCMissionStart::Match), "");
    CHECK_EQ(withText(GuardsScript, guard), "");

    CHECK_EQ(withText(Library, "library Tools;\r\nfunction Twice (integer n) : integer;\r\ncode\r\n    return(m);\r\n"
                               "endfunction;\r\ncode\r\nendlibrary.\r\n"),
             "Its script tools.abx has a mistake on line 4: undefined identifier.");
    mission.Remove(Library);
    CHECK_EQ(mission.Says(), "Its script tools.abx is missing.");
}

TEST_CASE("mission scripts: the check refuses nothing the load takes")
{
    MCProbeMission mission;

    // A unit's script that isn't there: its unit stands where it starts.
    mission.Remove(GuardsScript);
    CHECK_EQ(mission.Says(), "");

    // Those no unit runs, however wrong: the stand-in's for the player's force, and a pilot's no part has.
    mission.Put("data\\missions\\warriors\\players.abl", "nonsense");
    mission.Put("data\\missions\\warriors\\unused.abl", "nonsense");
    CHECK_EQ(mission.Says(), "");

    // Two units with one script, in other capitals: it's compiled once, as a second "module Guard" would be a mistake.
    mission.Put(GuardsScript, MCProbeMission::Unit("Guard"));
    std::string text(MissionText);
    text.replace(text.find("ul NumParts = 2"), std::string_view("ul NumParts = 2").size(), "ul NumParts = 3");
    text.replace(text.find("FITend"), std::string_view("FITend").size(),
                 "[Part3]\r\nul Pilot = 4\r\n\r\n[Warrior4]\r\nst Brain = \"GUARD\"\r\n\r\nFITend");
    text.replace(text.find("ul NumWarriors = 3"), std::string_view("ul NumWarriors = 3").size(), "ul NumWarriors = 4");
    mission.Put(MissionFile, text);
    CHECK_EQ(mission.Says(), "");
    CHECK_EQ(mission.Says(MCMissionStart::MatchWithUnits), "");
}

TEST_CASE("mission scripts: the check compiles them together, as the load does")
{
    MCProbeMission mission;

    // Right alone, but named as another is.
    mission.Put(GuardsScript, MCProbeMission::Unit("Probe"));
    CHECK_EQ(mission.Says(), "Its script guard.abl has a mistake on line 1: redefined identifier.");
    // Named as the players' units' script: the map's own is the one to change.
    mission.Put(GuardsScript, MCProbeMission::Unit("PBrain"));
    CHECK_EQ(mission.Says(), "Its script guard.abl has a mistake on line 1: redefined identifier.");
}

TEST_CASE("mission scripts: the check compiles the units' in the load's order, a mission's and a match's their own")
{
    MCProbeMission mission;
    // The second pilot declares what the third uses, whose part comes first.
    constexpr std::string_view SecondsScript = "data\\missions\\warriors\\second.abl";
    constexpr std::string_view ThirdsScript = "data\\missions\\warriors\\third.abl";
    mission.Put(MissionFile, "FITini\r\n[ABLibraries]\r\nst Library0 = \"tools\"\r\n"
                             "[Script]\r\nst ScenarioScript = \"probe\"\r\n[Warriors]\r\nul NumWarriors = 3\r\n"
                             "[Warrior1]\r\nst Brain = \"players\"\r\n[Warrior2]\r\nst Brain = \"second\"\r\n"
                             "[Warrior3]\r\nst Brain = \"third\"\r\n[Parts]\r\nul NumParts = 2\r\n"
                             "[Part1]\r\nul Pilot = 3\r\n[Part2]\r\nul Pilot = 2\r\n\r\nFITend\r\n");
    mission.Put(SecondsScript, "module Second : integer;\r\nvar\r\n    eternal boolean Signal;\r\ncode\r\n"
                               "    return(0);\r\nendmodule.\r\n");
    mission.Put(ThirdsScript,
                "module Third : integer;\r\ncode\r\n    Signal = TRUE;\r\n    return(0);\r\nendmodule.\r\n");
    mission.ByPilot = {SecondsScript, ThirdsScript};
    mission.ByPart = {ThirdsScript, SecondsScript};
    CHECK_EQ(mission.Says(), "");
    CHECK_EQ(mission.Says(MCMissionStart::MatchWithUnits),
             "Its script third.abl has a mistake on line 3: undefined identifier.");
    CHECK_EQ(mission.Says(MCMissionStart::Match), "");
}

TEST_CASE("mission scripts: an array past the script memory is a mistake on its line, not the end of the program")
{
    MCProbeMission mission;

    for (const std::string_view storage : {"eternal", "static"})
    {
        const MCTest::Scope scope{std::string(storage)};
        mission.Put(GuardsScript, std::format("module Guard : integer;\r\nvar\r\n    {} integer[9999, 9999] Huge;\r\n"
                                              "code\r\n    return(0);\r\nendmodule.\r\n",
                                              storage));
        CHECK_EQ(mission.Says(), "Its script guard.abl has a mistake on line 3: value out of range.");
    }
}

TEST_CASE(
    "mission scripts: brackets or statements without end in one another are a mistake, not the end of the program")
{
    MCProbeMission mission;
    // Within what a script may nest: as deep as the program's stack must hold, on every system.
    constexpr size_t Deep = 200;
    constexpr size_t WithoutEnd = 200000;
    const auto put = [&mission](size_t depth, std::string_view opens, std::string_view middle, std::string_view closes)
    {
        std::string text = "module Guard : integer;\r\ncode\r\n";

        for (size_t i = 0; i < depth; i++)
        {
            text += opens;
        }

        text += middle;

        for (size_t i = 0; i < depth; i++)
        {
            text += closes;
        }

        mission.Put(GuardsScript, text + "\r\n    return(0);\r\nendmodule.\r\n");
    };

    put(Deep, "if (Flag1) then ", "return(1);", " endif;");
    CHECK_EQ(mission.Says(), "");
    put(WithoutEnd, "if (Flag1) then ", "return(1);", " endif;");
    CHECK_EQ(mission.Says(), "Its script guard.abl has a mistake on line 3: nesting too deep.");
    put(1, "return(" + std::string(Deep, '('), "1", std::string(Deep, ')') + ");");
    CHECK_EQ(mission.Says(), "");
    put(1, "return(" + std::string(WithoutEnd, '('), "1", std::string(WithoutEnd, ')') + ");");
    CHECK_EQ(mission.Says(), "Its script guard.abl has a mistake on line 3: nesting too deep.");
}

TEST_CASE("mission scripts: types built on one another without end, or on themselves, are a mistake")
{
    MCProbeMission mission;
    const auto put = [&mission](std::string_view types)
    {
        mission.Put(GuardsScript,
                    std::format("module Guard : integer;\r\ntype\r\n{}var\r\n    static Last x;\r\ncode\r\n"
                                "    return(0);\r\nendmodule.\r\n",
                                types));
    };

    // A type of no size is worked out again by each type built on it, and by those it's built on in turn.
    const auto chain = [](size_t length)
    {
        std::string types = "    T0 = integer[0];\r\n";

        for (size_t i = 1; i < length; i++)
        {
            types += std::format("    T{} = T{}[1];\r\n", i, i - 1);
        }

        return types + std::format("    Last = T{}[1];\r\n", length - 1);
    };

    put(chain(100));
    CHECK_EQ(mission.Says(), "");
    put(chain(1000));
    CHECK(mission.Says().ends_with("nesting too deep."));

    std::string dimensions = "1";

    for (size_t i = 0; i < 1000; i++)
    {
        dimensions += ",1";
    }

    put(std::format("    Last = integer[{}];\r\n", dimensions));
    CHECK_EQ(mission.Says(), "Its script guard.abl has a mistake on line 3: nesting too deep.");
    put("    Last = Last[3];\r\n");
    CHECK_EQ(mission.Says(), "Its script guard.abl has a mistake on line 3: undefined identifier.");
    put("    Last = Last;\r\n");
    CHECK_EQ(mission.Says(), "Its script guard.abl has a mistake on line 3: undefined identifier.");
    // Nor a constant.
    mission.Put(GuardsScript,
                "module Guard : integer;\r\nconst\r\n    Own = Own;\r\ncode\r\n    return(0);\r\nendmodule.\r\n");
    CHECK_EQ(mission.Says(), "Its script guard.abl has a mistake on line 3: undefined identifier.");
}

/// A mission's file that says it has more parts than it does: the check ends with the last it has.
TEST_CASE("mission scripts: a count of parts past those there doesn't hold the check")
{
    MCProbeMission mission;
    constexpr std::string_view Count = "ul NumParts = 2";
    std::string text(MissionText);
    text.replace(text.find(Count), Count.size(), "ul NumParts = 4294967295");
    mission.Put(MissionFile, text);
    CHECK_EQ(mission.Says(), "");
    CHECK_EQ(mission.Says(MCMissionStart::MatchWithUnits), "");
    mission.Put(GuardsScript, "");
    CHECK(mission.Says() != "");
}

TEST_CASE("mission scripts: the check leaves the scripts of a mission being played alone")
{
    MCProbeMission mission;
    AblInit();
    REQUIRE_EQ(AblLoadLibrary(Library), 0);
    REQUIRE_EQ(AblPreProcess(Script), 1);
    CHECK(!MCCheckMissionScripts(Mission, MCMissionStart::Mission).has_value());
    CHECK_EQ(AblRuntime()->ModuleCount(), 2);
    // The names it compiled are its own: the load's own unit's is still new to it.
    CHECK_EQ(AblPreProcess(PlayersScript), 2);
    AblClose();
}

TEST_CASE("mission scripts: a mission that names no script says so, and one that can't be read is left to the load")
{
    MCProbeMission mission;
    mission.Put(MissionFile, "FITini\r\n[Script]\r\nl None = 0\r\nFITend\r\n");
    const std::optional<MCScriptFault> fault = MCCheckMissionScripts(Mission, MCMissionStart::Mission);
    REQUIRE(fault.has_value());
    CHECK_EQ(MCScriptFaultText("This map's script", *fault), "This map's script has no name in its mission file.");
    mission.Remove(MissionFile);
    CHECK(!MCCheckMissionScripts(Mission, MCMissionStart::Mission).has_value());
}
