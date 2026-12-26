#pragma once

// Port-only (Redux HD): the map editor's window of the systems without MFC (src/apps/MCEditor/window) run unseen by a
// script on a map of its own: what its tests share. Included as EditorTestGame.h is.

#include "EditorPlayedMap.h"
#include "EditorTestFiles.h"

#include "../../MCEditor/window/WindowProgram.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace MCEditorWindowRun
{
    /// <summary>The map maker's map the window's tests change.</summary>
    inline constexpr std::string_view OwnMap = "mine";
    /// <summary>Its mission.</summary>
    inline constexpr std::string_view OwnMission = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The plant.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "plant": { "type": "Processing Plant", "at": [160, 250] } },
  "objectives": {
    "team 1": [{ "do": "destroy buildings", "targets": ["plant"] }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    /// <summary>Makes <see cref="OwnMap"/> in <paramref name="game"/>, flat and empty but for its mission's plant.</summary>
    inline void MakeOwnMap(const MCEditorTestGame& game, std::string_view text = OwnMission)
    {
        const MCMissionReading reading = MCReadMission(text);
        MapDocument document;
        MCEditorPlay::MakeMap(document, reading.Mission);
        REQUIRE_EQ(
            MCEditorPlay::LinesOf(reading.Mistakes) + MCEditorPlay::LinesOf(mistakesOnMap(*document.map, reading)), "");
        putMission(*document.map, reading.Mission);
        REQUIRE(document.saveAll(game.MapPath(OwnMap), true));
        REQUIRE_EQ(MCEditorTestGame::Said(), "");
    }

    /// <summary>
    /// Runs the window by <paramref name="script"/> on the game in <paramref name="game"/>, unseen, with what else
    /// <paramref name="options"/> say, and checks that every step went well.
    /// </summary>
    /// <returns>What the script wrote: the editor's messages, a line each.</returns>
    inline std::string SaidBy(const MCEditorTestGame& game, const std::string& script, WindowOptions options = {})
    {
        constexpr int32_t Width = 1200;
        constexpr int32_t Height = 900;
        options.script = game.DataFolder() / "window.txt";
        options.size = std::pair(Width, Height);
        options.scale = 1.0f;
        MCEditorTestFiles::WriteBytes(options.script, script);
        std::ostringstream said;
        const int end = runEditorWindow(options, said);

        if (end != 0)
        {
            CHECK_EQ(said.str(), std::string());
        }

        CHECK_EQ(end, 0);
        return said.str();
    }

    /// <summary>
    /// Does the same, and checks that the editor said <paramref name="messages"/> alone. <paramref name="whenOpen"/> is
    /// called before the first step.
    /// </summary>
    inline void RunWindow(const MCEditorTestGame& game, const std::string& script, std::string_view messages = {},
                          std::function<void(MainWindow&)> whenOpen = {})
    {
        CHECK_EQ(SaidBy(game, script, {.isDark = true, .whenOpen = std::move(whenOpen)}), std::string(messages));
    }

    /// <summary>
    /// The bytes of each file a save writes of <see cref="OwnMap"/> and its mission, but for Redux HD's own pictures, drawn
    /// by the window alone, and the tiles to read ahead (.pre), which are those the program has used since it started.
    /// </summary>
    inline std::map<std::string, std::string> FilesOf(const MCEditorTestGame& game)
    {
        constexpr std::string_view Left[] = {".hd", ".pre"};
        std::map<std::string, std::string> files;

        for (const std::filesystem::path& folder : {game.TerrainFolder(), game.DataFolder() / "Missions"})
        {
            for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(folder))
            {
                if (entry.is_regular_file() && !std::ranges::contains(Left, entry.path().extension().string()))
                {
                    files.emplace(entry.path().lexically_relative(game.DataFolder()).string(),
                                  MCEditorTestFiles::Bytes(entry.path()));
                }
            }
        }

        return files;
    }
}
