#pragma once

// Port-only (Redux HD): the map maker's campaign that the tests of the map command (CampaignPlayTests.cpp) and of the
// Campaign box (CampaignBoxTests.cpp) make: its missions' texts, and the command that builds them.

#include "EditorTestFiles.h"
#include "EditorTestGame.h"

#include "../../MCEditor/MapCommand.h"

#include <filesystem>
#include <format>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace MCTestCampaign
{
    // The map command's exit codes.
    inline constexpr int Done = 0;
    inline constexpr int HasMistakes = 1;
    inline constexpr int NotRun = 2;

    /// <summary>Two missions on flat ground, each with a force: the second's is left out of a campaign.</summary>
    inline constexpr std::string_view Patrol = R"({
  "format": 1,
  "kind": "solo",
  "title": "The Patrol",
  "drop zones": [[150, 150]],
  "settings": { "resource points": 45000, "drop weight": 200 },
  "force": {
    "units": [
      { "type": "Mad Cat W" },
      { "type": "Commando A", "equipment": { "Laser": 1, "Machine Gun": 2 } }
    ],
    "pilots": ["Hawk", "Siren"]
  },
  "units": {
    "guard": { "type": "Armored Car", "at": [185, 150], "side": "enemy", "orders": { "do": "sentry" } }
  },
  "objectives": [{ "do": "destroy all enemies", "description": "Destroy the guard", "reward": 7500 }]
})";
    inline constexpr std::string_view River = R"({
  "format": 1,
  "kind": "solo",
  "title": "The River",
  "drop zones": [[120, 150]],
  "settings": { "resource points": 1000, "drop weight": 300 },
  "force": { "units": [{ "type": "Uller W" }], "pilots": ["Ronin"] },
  "units": {
    "keeper": { "type": "Armored Car", "at": [175, 150], "side": "enemy", "orders": { "do": "sentry" } }
  },
  "objectives": [{ "do": "destroy all enemies", "description": "Destroy the keeper", "reward": 2500 }]
})";
    /// <summary>A third, for the campaign the game plays: its middle one.</summary>
    inline constexpr std::string_view Ridge = R"({
  "format": 1,
  "kind": "solo",
  "title": "The Ridge",
  "drop zones": [[150, 120]],
  "settings": { "drop weight": 200 },
  "units": {
    "lookout": { "type": "Armored Car", "at": [150, 175], "side": "enemy", "orders": { "do": "sentry" } }
  },
  "objectives": [{ "do": "destroy all enemies", "description": "Destroy the lookout", "reward": 4000 }]
})";
    inline constexpr std::string_view Frontier = R"({
  "format": 1,
  "name": "Frontier Days",
  "summary": "Two days on the border, with one company.",
  "missions": ["patrol", ["river"]],
  "operations": ["Border", "Crossing"]
})";

    /// <summary>What a command said, and its exit code.</summary>
    struct Ran
    {
        int Code = NotRun;
        std::string Text;
    };

    inline Ran Run(const std::vector<std::string>& arguments)
    {
        std::ostringstream out;
        const int code = runMapCommand(arguments, out);
        return {.Code = code, .Text = out.str()};
    }

    inline std::filesystem::path CampaignText(const MCEditorTestGame& game, std::string_view name)
    {
        return game.DataFolder() / "Missions" / std::format("{}.campaign.json", name);
    }

    /// <summary>
    /// Copies the ground and the text of mission <paramref name="from"/> under the name <paramref name="to"/>, as a map maker
    /// may by hand: names the editor itself wouldn't give among them.
    /// </summary>
    inline void CopyMission(const MCEditorTestGame& game, std::string_view from, std::string_view to)
    {
        std::vector<std::filesystem::path> files;

        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(game.TerrainFolder()))
        {
            if (entry.path().stem() == from)
            {
                files.push_back(entry.path());
            }
        }

        REQUIRE(!files.empty());

        for (const std::filesystem::path& file : files)
        {
            std::filesystem::copy_file(file, game.TerrainFolder() / std::format("{}{}", to, file.extension().string()));
        }

        std::filesystem::copy_file(game.TextPath(from), game.TextPath(to));
    }

    /// <summary>The maps of both missions and their texts, not built, and the campaign's.</summary>
    inline void MakeFrontier(const MCEditorTestGame& game)
    {
        // The second on the other tile set, Cermak's.
        for (const auto& [name, ground, text] :
             {std::tuple{"patrol", "grass", Patrol}, std::tuple{"river", "sand", River}})
        {
            REQUIRE_EQ(Run({"new", name, "--solo", "--ground", ground}).Code, Done);
            MCEditorTestFiles::WriteBytes(game.TextPath(name), text);
        }

        MCEditorTestFiles::WriteBytes(CampaignText(game, "frontier"), Frontier);
    }
}
