#pragma once

#include "MCTest.h"
#include "abl/MCAblCompiler.h"
#include "abl/MCAblModule.h"
#include "abl/MCAblRuntime.h"
#include "abl/MCAblSymbolTable.h"
#include "lib/MCFitIniFile.h"
#include "main/MCGamePaths.h"
#include "mission/MCScriptCheck.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The ABL a retail mission loads, as its scenario loads it: its libraries, then its script, then each of its warriors'
// brains (once per file).

/// <summary>Compiles <paramref name="path"/>, a module, as the runtime does, without registering it.</summary>
inline std::expected<MCAblCompiledModule, MCAblCompileError> MCCompileModule(std::string_view path)
{
    return MCAblCompiler::Compile(
        AblSymbols(), path,
        {.Read = MCAblRuntime::ReadSource,
         .DeclareEternal = [](const MCAblType& type) { return AblRuntime()->DeclareEternal(type); }});
}

/// <summary>The ABL files a mission loads: its libraries (.abx), then its script and its warriors' brains (.abl).</summary>
struct MCMissionModules
{
    /// <summary>Its ABLibraries' Library0.. in order.</summary>
    std::vector<std::string> Libraries;
    /// <summary>Its script, then each warrior's brain, each file once, lower-cased.</summary>
    std::vector<std::string> Modules;
};

/// <summary>A game path lower-cased, as the scenario names a brain.</summary>
inline std::string MCLowerPath(std::string path)
{
    std::ranges::transform(path, path.begin(), [](char ch) { return static_cast<char>(std::tolower(ch)); });
    return path;
}

/// <summary>
/// The mission just loaded, <paramref name="mission"/> ("mis0401"), compiled the scripts its check lists for a start as
/// <paramref name="start"/>, in its order (mission/MCScriptCheck.h): what one takes, the other does.
/// </summary>
inline void MCCheckLoadedAsListed(std::string_view mission, MCMissionStart start)
{
    MCFitIniFile fit;
    REQUIRE_EQ(fit.Open(GamePath(MissionPath, mission, ".fit")), 0);
    const MCMissionScripts listed =
        MCMissionScriptsOf(MCMissionEntriesOf(fit), {.Mission = MissionPath, .Units = WarriorPath}, start);
    std::string expected;
    std::string loaded;

    for (const std::vector<std::string>& scripts : {listed.Libraries, {listed.Mission}, listed.Units})
    {
        for (const std::string& script : scripts)
        {
            // A unit's that isn't there is passed over.
            expected += MCAblRuntime::ReadSource(script).has_value() ? MCLowerPath(script) + "\n" : "";
        }
    }

    for (int32_t module = 0; module < AblRuntime()->ModuleCount(); module++)
    {
        loaded += AblRuntime()->Module(module).FileName + "\n";
    }

    CHECK_EQ(loaded, expected);
}

/// <summary>
/// The ABL files mission <paramref name="missionFit"/> (a game path, "data\missions\mis0101.fit") loads; none when it
/// won't open or has no script.
/// </summary>
inline std::optional<MCMissionModules> MCReadMissionModules(const std::string& missionFit)
{
    MCFitIniFile fit;

    if (fit.Open(missionFit) != NO_ERR || fit.SeekBlock("Script") != NO_ERR)
    {
        return std::nullopt;
    }

    const auto script = fit.Read<std::string>("ScenarioScript");

    if (!script.has_value())
    {
        return std::nullopt;
    }

    MCMissionModules modules;

    if (fit.SeekBlock("ABLibraries") == NO_ERR)
    {
        for (int32_t i = 0;; i++)
        {
            const auto library = fit.Read<std::string>(std::format("Library{}", i));

            if (!library)
            {
                break;
            }

            modules.Libraries.push_back(std::format("data\\missions\\{}.abx", *library));
        }
    }

    modules.Modules.push_back(std::format("data\\missions\\{}.abl", *script));

    if (fit.SeekBlock("Warriors") == NO_ERR)
    {
        const uint32_t numWarriors = fit.Read<uint32_t>("NumWarriors").value_or(0);

        for (uint32_t i = 1; i <= numWarriors; i++)
        {
            if (fit.SeekBlock(std::format("Warrior{}", i)) == NO_ERR)
            {
                if (const auto brain = fit.Read<std::string>("Brain"))
                {
                    std::string path = MCLowerPath(std::format("data\\missions\\warriors\\{}.abl", *brain));

                    if (!std::ranges::contains(modules.Modules, path))
                    {
                        modules.Modules.push_back(std::move(path));
                    }
                }
            }
        }
    }

    return modules;
}

/// <summary>
/// Every routine the scripts of mission <paramref name="mission"/> ("mis0101") call: the libraries it loads, its script
/// and its units' brains, compiled as the scenario compiles them. One that won't open or compile fails the test.
/// </summary>
inline std::vector<MCAblRoutineKey> MCMissionCalls(const std::string& mission)
{
    std::vector<MCAblRoutineKey> called;
    const std::optional<MCMissionModules> loaded =
        MCReadMissionModules(MCLowerPath(std::format("data\\missions\\{}.fit", mission)));
    REQUIRE(loaded.has_value());
    AblInit();

    for (const std::string& library : loaded->Libraries)
    {
        REQUIRE_EQ(AblLoadLibrary(library), 0);
    }

    // The libraries' calls, as the runtime registered them.
    for (int32_t handle = 0; handle < AblRuntime()->ModuleCount(); handle++)
    {
        std::ranges::copy(AblRuntime()->Module(handle).RoutinesCalled, std::back_inserter(called));
    }

    for (const std::string& module : loaded->Modules)
    {
        MCTest::Scope scope(module);
        auto compiled = MCCompileModule(module);
        CHECK(compiled.has_value());

        if (compiled.has_value())
        {
            std::ranges::copy(compiled->RoutinesCalled, std::back_inserter(called));
        }
    }

    AblClose();
    return called;
}

/// <summary>The names of <paramref name="keys"/>, between commas.</summary>
inline std::string MCRoutineNames(std::span<const MCAblRoutineKey> keys)
{
    std::string names;

    for (const MCAblRoutineKey key : keys)
    {
        names += std::format("{}{}", names.empty() ? "" : ", ", MCAblRoutineName(key));
    }

    return names;
}
