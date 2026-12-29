#pragma once

// Port-only (Redux HD): a mission of the game's with a name for one of its buildings, as a map maker's has
// (mission/MCBuildingLabels.h), for the tests of what a mission's start file takes from it.

#include "TestGame.h"

#include "lib/MCFile.h"
#include "lib/MCFitIniFile.h"
#include "main/MCGamePaths.h"
#include "mission/MCBuildingLabels.h"

#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

/// <summary>The mission's file in the tests' user folder, whose files come first; taken out again with this.</summary>
class MCNamedBuilding
{
public:
    MCNamedBuilding(std::string_view mission, const MCBuildingLabel& label)
        : _File(MCTestGame::UserFolder() / "data" / "Missions" / std::format("{}.fit", mission))
    {
        std::string text = TextOf(GamePath(MissionPath, mission, ".fit"));
        const size_t end = text.find("[Campaign]");
        REQUIRE(end != std::string::npos);
        std::filesystem::create_directories(_File.parent_path());
        std::ofstream(_File, std::ios::binary) << text.insert(end, BlockOf(label) + "\r\n");
    }

    ~MCNamedBuilding()
    {
        std::error_code error;
        std::filesystem::remove(_File, error);
    }

    MCNamedBuilding(const MCNamedBuilding&) = delete;
    MCNamedBuilding& operator=(const MCNamedBuilding&) = delete;

    /// <summary>The names in the start file <paramref name="name"/>.</summary>
    static std::vector<MCBuildingLabel> InStart(std::string_view name)
    {
        return MCBuildingLabels::In(StartText(name)).Labels;
    }

    /// <summary>All of the start file <paramref name="name"/>.</summary>
    static std::string StartText(std::string_view name) { return TextOf(GamePath(SaveTempPath, name, ".fit")); }

    /// <summary>The block of a mission's file that has <paramref name="label"/> alone.</summary>
    static std::string BlockOf(const MCBuildingLabel& label)
    {
        std::string block;

        for (const std::string& line : MCBuildingLabels::Lines({label}))
        {
            block += line + "\r\n";
        }

        return block;
    }

private:
    static std::string TextOf(const std::string& path)
    {
        MCFile file;
        REQUIRE_EQ(file.Open(path), 0);
        std::string text(file.GetLength(), '\0');
        file.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), text.size()));
        return text;
    }

    std::filesystem::path _File;
};
