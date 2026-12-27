#include "mission/MCMissionScripts.h"

#include "abl/MCAblModuleRegistry.h"

#include <algorithm>
#include <cctype>
#include <expected>
#include <format>
#include <utility>

namespace
{
    constexpr std::string_view LibraryBlock = "ABLibraries";
    constexpr std::string_view LibraryFormat = "Library{}";
    constexpr std::string_view ScriptBlock = "Script";
    constexpr std::string_view ScriptKey = "ScenarioScript";
    constexpr std::string_view PartsBlock = "Parts";
    constexpr std::string_view PartsKey = "NumParts";
    constexpr std::string_view PartFormat = "Part{}";
    constexpr std::string_view PlayersPartKey = "PlayerPart";
    constexpr std::string_view PilotKey = "Pilot";
    constexpr std::string_view PilotsBlock = "Warriors";
    constexpr std::string_view PilotsKey = "NumWarriors";
    constexpr std::string_view PilotFormat = "Warrior{}";
    constexpr std::string_view UnitScriptKey = "Brain";
    /// <summary>
    /// The script of the players' units: a match's start names it for every one, and so do the profiles of the game's own
    /// pilots and crews. A few of LosTech's have one of their own, which isn't looked at: nobody has picked them yet.
    /// </summary>
    constexpr std::string_view PlayersScript = "pbrain";
    constexpr std::string_view LibraryExtension = ".abx";
    constexpr std::string_view ScriptExtension = ".abl";

    constexpr std::string_view MistakeFormat = "{} {} has a mistake on line {}: {}.";
    constexpr std::string_view MissingFormat = "{} {} is missing.";
    constexpr std::string_view NoScriptFormat = "{} has no name in its mission file.";
    /// <summary>In place of the compiler's words ("Cannot open source file") at a line that includes a file.</summary>
    constexpr std::string_view IncludeMistake = "the file it includes is missing";

    std::string Lowered(std::string_view text)
    {
        std::string lower(text);
        std::ranges::transform(lower, lower.begin(),
                               [](char ch) { return static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); });
        return lower;
    }

    std::string NameOf(std::string_view path)
    {
        const size_t folder = path.find_last_of("\\/");
        return std::string(path.substr(folder == std::string_view::npos ? 0 : folder + 1));
    }

    MCScriptFault FaultOf(const MCAblCompileError& error)
    {
        return {.File = NameOf(error.FileName),
                .Line = error.LineNumber,
                .Mistake = error.Code == MCAblSyntaxError::SourceFileOpen ? std::string(IncludeMistake)
                                                                          : Lowered(MCAblSyntaxErrorText(error.Code))};
    }

    MCScriptFault Missing(std::string_view path)
    {
        return {.File = NameOf(path), .Line = 0, .Mistake = {}};
    }

    std::string UnitPath(const MCScriptFolders& folders, std::string_view script)
    {
        return Lowered(folders.Units + std::string(script) + std::string(ScriptExtension));
    }

    /// <summary>
    /// The numbers of the pilots of <paramref name="mission"/>'s own units, the player's stand-ins left out, in the order
    /// that a start as <paramref name="start"/> writes them: a match by its parts (MCReadComputerUnits), any other by the
    /// pilots' numbers, up to the last its file counts.
    /// </summary>
    std::vector<uint32_t> PilotsOf(const MCMissionEntries& mission, MCMissionStart start)
    {
        std::vector<uint32_t> pilots;
        const uint32_t parts = mission.Number(PartsBlock, PartsKey).value_or(0);

        for (uint32_t number = 1; number <= parts; number++)
        {
            const std::string part = std::format(PartFormat, number);

            // The load ends the game at a part the file lacks, for another reason than its scripts: here it ends the look,
            // however many the file says it has (a damaged one's 4294967295).
            if (!mission.HasBlock(part))
            {
                break;
            }

            if (mission.Flag(part, PlayersPartKey))
            {
                continue;
            }

            if (const std::optional<uint32_t> pilot = mission.Number(part, PilotKey); pilot.has_value())
            {
                pilots.push_back(*pilot);
            }
        }

        if (start == MCMissionStart::Mission)
        {
            const uint32_t last = mission.Number(PilotsBlock, PilotsKey).value_or(0);
            std::erase_if(pilots, [last](uint32_t pilot) { return pilot == 0 || pilot > last; });
            std::ranges::sort(pilots);
        }

        return pilots;
    }

    /// <summary>The first of <paramref name="scripts"/> that ends the load, in their order; none when they let it start.</summary>
    std::optional<MCScriptFault> FirstFault(const MCMissionScripts& scripts, const MCAblSourceReader& read)
    {
        MCAblSymbolTable symbols;
        int32_t eternals = 0;
        // As a mission's load has them (MCScenario::Load's AblInit): without the debugger.
        MCAblModuleRegistry registry(
            symbols, {.Read = read,
                      .DeclareEternal = [&eternals](const MCAblType& type) -> std::expected<int32_t, MCAblSyntaxError>
                      {
                          const MCAblSyntaxError fault = MCAblEternalFault(eternals, type);
                          return fault == MCAblSyntaxError::None ? std::expected<int32_t, MCAblSyntaxError>(eternals++)
                                                                 : std::unexpected(fault);
                      }});

        // What stops the load at a file it can't do without: a mistake in it, or its absence.
        const auto stopped = [](const std::expected<int32_t, MCAblCompileError>& handle, std::string_view path)
        {
            return !handle.has_value() ? std::optional(FaultOf(handle.error()))
                   : *handle < 0       ? std::optional(Missing(path))
                                       : std::nullopt;
        };

        for (const std::string& library : scripts.Libraries)
        {
            if (std::optional<MCScriptFault> fault = stopped(registry.LoadLibrary(library), library); fault.has_value())
            {
                return fault;
            }
        }

        if (scripts.Mission.empty())
        {
            return MCScriptFault{};
        }

        if (std::optional<MCScriptFault> fault = stopped(registry.PreProcess(scripts.Mission), scripts.Mission);
            fault.has_value())
        {
            return fault;
        }

        for (const std::string& script : scripts.Units)
        {
            // One that isn't there doesn't stop the load: its units stand where they start.
            if (const std::expected<int32_t, MCAblCompileError> handle = registry.PreProcess(script);
                !handle.has_value())
            {
                return FaultOf(handle.error());
            }
        }

        return std::nullopt;
    }
}

std::vector<std::string> MCLibrariesOf(const MCMissionEntries& mission)
{
    std::vector<std::string> libraries;

    while (std::optional<std::string> name = mission.Text(LibraryBlock, std::format(LibraryFormat, libraries.size())))
    {
        libraries.push_back(std::move(*name));
    }

    return libraries;
}

MCMissionScripts MCMissionScriptsOf(const MCMissionEntries& mission, const MCScriptFolders& folders,
                                    MCMissionStart start)
{
    MCMissionScripts scripts;

    for (const std::string& library : MCLibrariesOf(mission))
    {
        scripts.Libraries.push_back(folders.Mission + library + std::string(LibraryExtension));
    }

    if (const std::optional<std::string> script = mission.Text(ScriptBlock, ScriptKey);
        script.has_value() && !script->empty())
    {
        scripts.Mission = folders.Mission + *script + std::string(ScriptExtension);
    }

    const auto add = [&](std::string_view script)
    {
        std::string path = UnitPath(folders, script);

        if (!std::ranges::contains(scripts.Units, path))
        {
            scripts.Units.push_back(std::move(path));
        }
    };

    // A match's start has its players' warriors before the map's, any other's after.
    if (start != MCMissionStart::Mission)
    {
        add(PlayersScript);
    }

    if (start != MCMissionStart::Match)
    {
        for (const uint32_t pilot : PilotsOf(mission, start))
        {
            if (const std::optional<std::string> script = mission.Text(std::format(PilotFormat, pilot), UnitScriptKey);
                script.has_value())
            {
                add(*script);
            }
        }
    }

    add(PlayersScript);
    return scripts;
}

std::optional<MCScriptFault> MCScriptFaultOf(const MCMissionScripts& scripts, const MCAblSourceReader& read)
{
    std::optional<MCScriptFault> fault = FirstFault(scripts, read);

    // Loaded last, the players' script is the one refused where a map's has its name, but the map maker's is the one to
    // change: named by looking again with the players' first.
    if (fault.has_value() && Lowered(fault->File) == std::string(PlayersScript) + std::string(ScriptExtension))
    {
        MCMissionScripts playersFirst = scripts;
        std::ranges::stable_partition(playersFirst.Units, [&fault](const std::string& script)
                                      { return Lowered(NameOf(script)) == Lowered(fault->File); });

        if (std::optional<MCScriptFault> maps = FirstFault(playersFirst, read);
            maps.has_value() && Lowered(maps->File) != Lowered(fault->File))
        {
            return maps;
        }
    }

    return fault;
}

std::string MCScriptFaultText(std::string_view whose, const MCScriptFault& fault)
{
    if (fault.File.empty())
    {
        return std::vformat(NoScriptFormat, std::make_format_args(whose));
    }

    return fault.Line == 0
               ? std::vformat(MissingFormat, std::make_format_args(whose, fault.File))
               : std::vformat(MistakeFormat, std::make_format_args(whose, fault.File, fault.Line, fault.Mistake));
}
