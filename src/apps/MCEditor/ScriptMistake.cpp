#include "stdafx.h"
#include "ScriptMistake.h"

#include "EditorFiles.h"
#include "EditorMap.h"
#include "FinishedMaps.h"
#include "GameFiles.h"
#include "MissionScriptText.h"
#include "MissionWriteBack.h"
#include "lib/MCFitText.h"
#include "mission/MCMissionScripts.h"

#include <algorithm>
#include <format>

namespace
{
    constexpr std::string_view MISSIONS = "data\\missions\\";
    constexpr std::string_view UNITS = "data\\missions\\warriors\\";
    constexpr std::string_view MISSION_EXTENSION = ".fit";
    /// <summary>What a mistake is said of (MCScriptFaultText).</summary>
    constexpr std::string_view THE_SCRIPT = "The script";
    /// <summary>What a flag that is on starts with, as the game reads one (MCFitIniFile), but for a number.</summary>
    constexpr char YES = 't';

    std::optional<std::string> textOf(const GameFileReader& read, std::string_view path)
    {
        const std::optional<std::vector<uint8_t>> bytes = read(path);
        return bytes.has_value() ? std::optional(std::string(bytes->begin(), bytes->end())) : std::nullopt;
    }

    MCMissionEntries entriesOf(const MCFitText& mission)
    {
        return {.Text = [&mission](std::string_view block, std::string_view name)
                { return mission.Value(block, name); },
                .Number = [&mission](std::string_view block, std::string_view name) -> std::optional<uint32_t>
                {
                    const std::optional<double> number = mission.Number(block, name);
                    return number.has_value() && *number >= 0 ? std::optional(static_cast<uint32_t>(*number))
                                                              : std::nullopt;
                },
                .Flag =
                    [&mission](std::string_view block, std::string_view name)
                {
                    const std::optional<std::string> value = mission.Value(block, name);
                    return value.has_value() &&
                           (lowerOf(*value).starts_with(YES) || mission.Number(block, name).value_or(0) != 0);
                },
                .HasBlock = [&mission](std::string_view block) { return mission.HasBlock(block); }};
    }

    std::string notThere(std::string_view path)
    {
        return std::format("The editor cannot check the scripts: the game does not have the file {}.", path);
    }

    ScriptLook scriptMistakeOfWritten(const EditorMap& map, const CString& name,
                                      const std::expected<WrittenMission, std::string>& written)
    {
        if (!written.has_value())
        {
            // A save says why, or finds the mistake in the files it writes.
            TRACE("The scripts of %s weren't looked through: %s\n", static_cast<LPCTSTR>(name),
                  written.error().c_str());
            return {.unchecked = std::format("The editor cannot check the scripts: {}.", written.error())};
        }

        return scriptMistakeOf(name, map.isMatchMap(), written->reader());
    }
}

ScriptLook scriptMistakeOf(const CString& name, bool isMatch, const GameFileReader& read)
{
    ScriptLook look;
    const GameFiles files(EditorDataPath() + "\\");
    const auto source = [&](std::string_view path)
    {
        std::optional<std::string> text = textOf(read, path);

        if (!text.has_value())
        {
            look.files.insert(lowerOf(path));
            text = textOf(readerOf(files), path);
        }

        return text;
    };

    const std::string missionPath = std::string(MISSIONS) + static_cast<LPCTSTR>(name) + std::string(MISSION_EXTENSION);
    const std::optional<std::string> mission = source(missionPath);

    if (!mission.has_value())
    {
        look.unchecked = notThere(missionPath);
        return look;
    }

    const MCFitText fit(*mission);
    const MCMissionScripts scripts =
        MCMissionScriptsOf(entriesOf(fit), {std::string(MISSIONS), std::string(UNITS)},
                           isMatch ? MCMissionStart::MatchWithUnits : MCMissionStart::Mission);

    // The libraries are the game's own: in a folder without them, nothing here tells how its scripts run.
    if (const auto missing =
            std::ranges::find_if(scripts.Libraries, [&source](const std::string& library) { return !source(library); });
        missing != scripts.Libraries.end())
    {
        look.unchecked = notThere(*missing);
        return look;
    }

    const std::optional<MCScriptFault> fault = MCScriptFaultOf(scripts, source);

    if (fault.has_value())
    {
        look.mistake = MCScriptFaultText(THE_SCRIPT, *fault);
    }

    return look;
}

ScriptLook scriptMistakeIn(EditorMap& map, const CString& name)
{
    return scriptMistakeOfWritten(map, name, writeScripts(map, name));
}

ScriptLook scriptMistakeWith(EditorMap& map, const std::string& ownPart, const CString& called)
{
    ScriptLook look = scriptMistakeOfWritten(map, WrittenMission::NAME, writeScripts(map, std::optional(ownPart)));

    // The name it's written under for this is no file of the map maker's.
    if (const size_t at = look.mistake.has_value() ? look.mistake->find(WrittenMission::NAME) : std::string::npos;
        at != std::string::npos)
    {
        look.mistake->replace(at, std::string_view(WrittenMission::NAME).size(), static_cast<LPCTSTR>(called));
    }

    return look;
}
