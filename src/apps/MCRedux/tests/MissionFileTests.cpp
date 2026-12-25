// Port-only (Redux HD; the workspace's SPEC-mission-files.md): a mission's text put on a map, and a map's mission as its
// text (MCEditor/MissionFile.h), on the map editor's core without its windows (src/mac/CMakeLists.txt's mc_editor).
#ifndef _WIN32

#include "../../MCEditor/stdafx.h"

#include "../../MCEditor/ControlLink.h"
#include "../../MCEditor/EditorFiles.h"
#include "../../MCEditor/MapDocument.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionRecordSet.h"
#include "../../MCEditor/MultiMap.h"
#include "../../MCEditor/MoverObject.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/UnitBrain.h"
#include "EditorTestGame.h"
#include "MCCore.h"
#include "MCTest.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    /// <summary>
    /// The environment variable that names a folder of an editor's missions with their maps: FitAbl.mdb, its database, and
    /// a folder "terrain" with each one's .fit, .elv and .obj. MissionsWanted: the names of those to try, all by default.
    /// </summary>
    constexpr const char* MissionsVariable = "MC_EDITOR_MISSIONS";
    constexpr const char* MissionsWanted = "MC_EDITOR_MISSION";

    std::string Bytes(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

    /// <summary>The files of <paramref name="folder"/> and the folders in it, by their paths there.</summary>
    std::map<std::string, std::string> FilesIn(const std::filesystem::path& folder)
    {
        std::map<std::string, std::string> files;

        for (const auto& entry : std::filesystem::recursive_directory_iterator(folder))
        {
            if (entry.is_regular_file())
            {
                files.emplace(entry.path().lexically_relative(folder).string(), Bytes(entry.path()));
            }
        }

        return files;
    }

    /// <summary>The mistakes of <paramref name="mistakes"/>, a line each: its line in the text, and what it says.</summary>
    std::string LinesOf(const std::vector<MCTextMistake>& mistakes)
    {
        std::string lines;

        for (const MCTextMistake& mistake : mistakes)
        {
            lines += std::format("{}: {}\n", mistake.At.Line, mistake.What);
        }

        return lines;
    }

    /// <summary>Names the first line in which two texts differ.</summary>
    std::string FirstDifference(const std::string& before, const std::string& after)
    {
        std::istringstream a(before);
        std::istringstream b(after);
        std::string was;
        std::string is;

        for (int line = 1; true; line++)
        {
            const bool hasWas = static_cast<bool>(std::getline(a, was));
            const bool hasIs = static_cast<bool>(std::getline(b, is));

            if (!hasWas && !hasIs)
            {
                return "the same";
            }

            if (hasWas != hasIs || was != is)
            {
                return std::format("line {}: \"{}\" is \"{}\"", line, hasWas ? was : "(none)", hasIs ? is : "(none)");
            }
        }
    }
}

/// <summary>
/// Every mission of an editor's database, opened and saved, then written as text, put from it on its map as it was, and
/// saved again: the same files, byte for byte.
/// </summary>
TEST_CASE("Mission file: an editor's missions are the same after their text (MC_EDITOR_MISSIONS)")
{
    const char* variable = std::getenv(MissionsVariable);

    if (variable == nullptr || !MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::filesystem::path missions = variable;
    std::vector<std::string> names;

    if (const char* wanted = std::getenv(MissionsWanted); wanted != nullptr)
    {
        std::istringstream list(wanted);
        std::copy(std::istream_iterator<std::string>(list), {}, std::back_inserter(names));
    }
    else
    {
        for (const auto& entry : std::filesystem::directory_iterator(missions / "terrain"))
        {
            if (entry.path().extension() == ".elv")
            {
                names.push_back(entry.path().stem().string());
            }
        }
    }

    MCTestGame::OpenFastFiles();
    const MCEditorTestGame game("missions");
    game.TakeDatabase(missions / "FitAbl.mdb");

    for (const std::string& name : names)
    {
        const auto takeMap = [&]
        {
            for (const std::string_view extension : {".fit", ".elv", ".obj"})
            {
                std::filesystem::copy_file(missions / "terrain" / std::format("{}{}", name, extension),
                                           game.TerrainFolder() / std::format("{}{}", name, extension),
                                           std::filesystem::copy_options::overwrite_existing);
            }
        };

        takeMap();
        MCMissionSource mission;
        std::string text;
        std::map<std::string, std::string> before;

        {
            MapDocument document;
            REQUIRE(document.openMissions() != nullptr);

            if (!document.loadMission(CString(name.c_str())))
            {
                FAIL_CHECK(std::format("{} doesn't open: {}", name, MCEditorTestGame::Said()));
                continue;
            }

            mission = missionOf(*document.map);
            text = MCMissionText(mission);

            if (const char* out = std::getenv("MC_EDITOR_TEXTS"); out != nullptr)
            {
                std::ofstream(std::filesystem::path(out) / (name + std::string(MCMissionSourceSuffix))) << text;
            }

            CHECK(document.saveAll(game.MapPath(name), true));
            before = FilesIn(game.DataFolder());
        }

        takeMap();
        const MCMissionReading reading = MCReadMission(text);
        CHECK_EQ(std::format("{}: {}", name, LinesOf(reading.Mistakes)), std::format("{}: ", name));
        CHECK(reading.Mission == mission);
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMap(game.MapPath(name), mission.Kind == MCMissionKind::Match));
        CHECK_EQ(std::format("{}: {}", name, LinesOf(mistakesOnMap(*document.map, reading))),
                 std::format("{}: ", name));
        putMission(*document.map, reading.Mission);
        CHECK_EQ(FirstDifference(text, MCMissionText(missionOf(*document.map))), "the same");
        CHECK(document.saveAll(game.MapPath(name), true));
        const std::map<std::string, std::string> after = FilesIn(game.DataFolder());

        for (const auto& [file, bytes] : before)
        {
            const auto found = after.find(file);
            const std::string difference =
                found == after.end() ? "isn't written" : FirstDifference(bytes, found->second);
            CHECK_EQ(std::format("{}: {}", file, difference), std::format("{}: the same", file));
        }

        CHECK_EQ(after.size(), before.size());
        static_cast<void>(MCEditorTestGame::Said());
    }
}
#endif
