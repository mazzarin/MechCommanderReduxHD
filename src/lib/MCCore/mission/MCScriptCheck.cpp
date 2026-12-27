#include "stdafx.h"
#include "mission/MCScriptCheck.h"
#include "abl/MCAblRuntime.h"
#include "lib/MCFitIniFile.h"
#include "main/MCGamePaths.h"

namespace
{
    constexpr std::string_view MissionExtension = ".fit";

    /// <summary>Entry <paramref name="name"/> of <paramref name="mission"/>'s block <paramref name="block"/>; none without it.</summary>
    template <MCFitValue T>
    auto EntryOf(MCFitIniFile& mission, std::string_view block, std::string_view name) -> std::optional<T>
    {
        if (mission.SeekBlock(block) != 0)
        {
            return std::nullopt;
        }

        MCFitResult<T> value = mission.Read<T>(name);
        return value.has_value() ? std::optional(std::move(*value)) : std::nullopt;
    }
}

auto MCMissionEntriesOf(MCFitIniFile& mission) -> MCMissionEntries
{
    return {.Text = [&mission](std::string_view block, std::string_view name)
            { return EntryOf<std::string>(mission, block, name); },
            .Number = [&mission](std::string_view block, std::string_view name)
            { return EntryOf<uint32_t>(mission, block, name); },
            .Flag = [&mission](std::string_view block, std::string_view name)
            { return EntryOf<bool>(mission, block, name).value_or(false); },
            .HasBlock = [&mission](std::string_view block) { return mission.SeekBlock(block) == 0; }};
}

auto MCCheckMissionScripts(std::string_view mission, MCMissionStart start, const MCAblSourceReader& read)
    -> std::optional<MCScriptFault>
{
    const MCAblSourceReader reader = read ? read : MCAblSourceReader(MCAblRuntime::ReadSource);
    const std::string path = GamePath(MissionPath, mission, MissionExtension);
    const std::optional<std::string> text = reader(path);
    MCFitIniFile file;

    if (!text.has_value() || file.OpenImage(path, std::vector<uint8_t>(text->begin(), text->end())) != 0)
    {
        SDL_Log("Script check: the mission %s can't be read", path.c_str());
        return std::nullopt;
    }

    const MCMissionScripts scripts = MCMissionScriptsOf(MCMissionEntriesOf(file), {MissionPath, WarriorPath}, start);
    file.Close();
    std::optional<MCScriptFault> fault = MCScriptFaultOf(scripts, reader);

    if (fault.has_value())
    {
        SDL_Log("Script check: %s can't start: %s", path.c_str(), MCScriptFaultText("the script", *fault).c_str());
    }

    return fault;
}
