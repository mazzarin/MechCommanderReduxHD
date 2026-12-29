#pragma once

// Port-only (Redux HD): the map editor's window of the systems without MFC (src/apps/MCEditor/window) run unseen by a
// script on a map of its own: what its tests share. Included as EditorTestGame.h is.

#include "EditorPlayedMap.h"
#include "EditorTestFiles.h"

#include "../../MCEditor/window/WindowProgram.h"

#include <algorithm>
#include <filesystem>
#include <format>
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

    /// <summary>Puts a hangar in the middle of the map open.</summary>
    inline constexpr std::string_view PlaceHangar = "key Cmd+Shift+F\n"
                                                    "type hangar\n"
                                                    "click piece Hangar\n"
                                                    "click cell 180,180\n"
                                                    "key Esc\n"
                                                    "menu Tools > Select\n";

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

    /// <summary>A game of its own with <see cref="OwnMap"/> in it.</summary>
    struct OwnGame
    {
        OwnGame(const char* name, std::string_view text) : Game(name)
        {
            MCTestGame::OpenFastFiles();
            Game.TakeUnitArchive();
            MakeOwnMap(Game, text);
        }

        MCEditorTestGame Game;
    };

    /// <summary>
    /// The same with the map open. The document is made after the game: the one that makes the map there takes the
    /// editor's shared parts with it as it goes.
    /// </summary>
    struct OwnGameOpen : OwnGame
    {
        OwnGameOpen(const char* name, std::string_view text) : OwnGame(name, text)
        {
            REQUIRE(Document.openMissions() != nullptr);
            REQUIRE(Document.openMission(CString(std::string(OwnMap).c_str()), true));
        }

        EditorMap& Map() { return *Document.map; }

        /// <summary>The mission as its text has it.</summary>
        std::string Text() { return MCMissionText(missionOf(Map())); }

        MapDocument Document;
    };

    /// <summary>
    /// Runs the window by <paramref name="script"/> on the game in <paramref name="game"/>, unseen, with what else
    /// <paramref name="options"/> say, and checks that every step went well.
    /// </summary>
    /// <returns>What the script wrote: the editor's messages, a line each.</returns>
    inline std::string SaidBy(const MCEditorTestGame& game, const std::string& script, WindowOptions options = {})
    {
        constexpr std::pair<int32_t, int32_t> Size = {1200, 900};
        options.script = game.DataFolder() / "window.txt";
        options.size = options.size.value_or(Size);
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

    /// <summary>What the window does with <see cref="OwnMap"/> between opening and saving it.</summary>
    inline std::string OpenedAndSaved(std::string_view steps)
    {
        return std::format("menu File > Open...\n"
                           "type {0}\n"
                           "key Enter\n"
                           "expect title {0}\n"
                           "{1}"
                           "key Cmd+S\n",
                           OwnMap, steps);
    }

    /// <summary>
    /// The mission <paramref name="steps"/> make in the window of the map of <paramref name="mission"/>, as it's saved,
    /// with <paramref name="messages"/> alone said; in a game of its own, <paramref name="name"/>.
    /// </summary>
    inline MCMissionSource SavedBy(const char* name, std::string_view mission, std::string_view steps,
                                   std::string_view messages = {})
    {
        const OwnGame own(name, mission);
        RunWindow(own.Game, OpenedAndSaved(steps), messages);
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMission(CString(std::string(OwnMap).c_str()), true));
        return missionOf(*document.map);
    }

    /// <summary>The part of <paramref name="bytes"/> round <paramref name="at"/> on one line, to be read in a failed check.</summary>
    inline std::string PartAt(const std::string& bytes, size_t at)
    {
        constexpr size_t Before = 40;
        constexpr size_t Length = 100;
        const size_t begin = at - (std::min)(at, Before);
        std::string part = bytes.substr(begin, Length);
        std::ranges::replace(part, '\n', '|');
        return part;
    }

    /// <summary>The files that aren't in both, or not the same, a line each, with where a file's bytes part.</summary>
    inline std::string DifferentFiles(const std::map<std::string, std::string>& ones,
                                      const std::map<std::string, std::string>& others)
    {
        std::string different;

        for (const auto& [name, bytes] : ones)
        {
            const auto other = others.find(name);

            if (other == others.end())
            {
                different += name + "\n";
            }
            else if (other->second != bytes)
            {
                const auto at = static_cast<size_t>(std::ranges::mismatch(bytes, other->second).in1 - bytes.begin());
                different += std::format("{}: {} / {}\n", name, PartAt(bytes, at), PartAt(other->second, at));
            }
        }

        for (const auto& [name, bytes] : others)
        {
            different += ones.contains(name) ? "" : name + "\n";
        }

        return different;
    }

    /// <summary>
    /// Runs <paramref name="steps"/> on the map of <paramref name="mission"/> in the window, and checks that it's saved as
    /// the map of <paramref name="changed"/> is by the editor's own tools, with <paramref name="messages"/> alone said.
    /// </summary>
    inline void CheckSavedAs(std::string_view mission, std::string_view steps, std::string_view changed,
                             std::string_view messages = {})
    {
        MCTestGame::OpenFastFiles();
        std::map<std::string, std::string> byWindow;

        {
            const MCEditorTestGame game("window-boxes");
            game.TakeUnitArchive();
            MakeOwnMap(game, mission);
            RunWindow(game, OpenedAndSaved(steps), messages);
            byWindow = FilesOf(game);
        }

        const MCEditorTestGame game("window-boxes-tools");
        game.TakeUnitArchive();
        MakeOwnMap(game, changed);
        CHECK_EQ(DifferentFiles(byWindow, FilesOf(game)), "");
    }
}
