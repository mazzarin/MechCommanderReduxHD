#include "stdafx.h"
#include "MapCommandParts.h"
#include "EditorMap.h"
#include "GameFiles.h"
#include "MapPicture.h"
#include "MapProblems.h"
#include "MissionFile.h"
#include "miniz.h"

#include <format>
#include <fstream>

// The map command's picture: the map from straight above, in a PNG file.

namespace
{
    constexpr std::string_view PICTURE_EXTENSION = ".png";
    /// <summary>The game's own font that the names are in: capitals 8 pixels tall.</summary>
    constexpr std::string_view FONT_FILE = "data\\fonts\\white10.fnt";
    constexpr int32_t COLOR_BYTES = 3;

    /// <summary>
    /// The cells units can't go to from the map's edge inwards, row by row: a map's corners are past where the game lets
    /// anything move. Empty when that can't be worked out.
    /// </summary>
    std::vector<bool> offLimitsOf(CommandMap& open)
    {
        const ScenarioMap* movement = open.document.movementNow();

        if (movement == nullptr)
        {
            return {};
        }

        const int32_t cols = open.map().maxRow * MAP_CELLS_PER_TILE;
        const int32_t rows = open.map().maxCol * MAP_CELLS_PER_TILE;
        std::vector<bool> reached(static_cast<size_t>(cols) * static_cast<size_t>(rows), false);
        std::vector<MCMapCell> toLook;
        const auto look = [&](int32_t col, int32_t row)
        {
            const auto place = static_cast<size_t>(row) * static_cast<size_t>(cols) + static_cast<size_t>(col);

            if (col >= 0 && row >= 0 && col < cols && row < rows && !reached[place] &&
                isCellBlocked(*movement, col, row))
            {
                reached[place] = true;
                toLook.push_back({.Col = col, .Row = row});
            }
        };

        for (int32_t col = 0; col < cols; col++)
        {
            look(col, 0);
            look(col, rows - 1);
        }

        for (int32_t row = 0; row < rows; row++)
        {
            look(0, row);
            look(cols - 1, row);
        }

        while (!toLook.empty())
        {
            const auto [col, row] = toLook.back();
            toLook.pop_back();
            look(col - 1, row);
            look(col + 1, row);
            look(col, row - 1);
            look(col, row + 1);
        }

        return reached;
    }

    CommandResult<void> writePicture(const std::filesystem::path& path, const MapPicture& picture)
    {
        size_t size = 0;
        const std::unique_ptr<void, decltype(&mz_free)> png(
            tdefl_write_image_to_png_file_in_memory(picture.rgb.data(), picture.width, picture.height, COLOR_BYTES,
                                                    &size),
            &mz_free);
        std::ofstream file(path, std::ios::binary);

        if (png == nullptr || !file.write(static_cast<const char*>(png.get()), static_cast<std::streamsize>(size)) ||
            !file.flush())
        {
            const std::u8string name = path.u8string();
            return std::unexpected(
                std::format("Couldn't write the picture {}.", std::string(name.begin(), name.end())));
        }

        return {};
    }
}

CommandReport pictureCommand(const CommandOptions& options)
{
    const std::string out = options.out.empty() ? options.name + std::string(PICTURE_EXTENSION) : options.out;
    const std::filesystem::path path =
        options.startFolder / std::filesystem::path(std::u8string(out.begin(), out.end()));

    // A picture is written over the one before, but over nothing else.
    if (!isSameName(path.extension().string(), PICTURE_EXTENSION))
    {
        return CommandReport::notRun(std::format("--out must be a .png file, not {}.", out));
    }

    const CommandResult<std::unique_ptr<CommandMap>> open = openCommandMap(options.name);

    if (!open)
    {
        return CommandReport::notRun(open.error());
    }

    const CommandResult<CellArea> area = areaOf((*open)->map(), options);

    if (!area)
    {
        return CommandReport::notRun(area.error());
    }

    const std::optional<std::vector<uint8_t>> fontFile = GameFiles((*open)->document.dataPath).read(FONT_FILE);
    const std::optional<PictureFont> font = fontFile.has_value() ? PictureFont::read(*fontFile) : std::nullopt;

    if (!font.has_value())
    {
        return CommandReport::notRun("The game's folder has no font for the picture's names (WHITE10.FNT).");
    }

    // Without a mission, a map's own is only what the editor starts one with.
    const MCMissionSource mission = (*open)->hasMission() ? missionOf((*open)->map()) : MCMissionSource{};
    const MapPicture picture = drawMap((*open)->map(), mission, *area, offLimitsOf(**open), *font);

    if (const CommandResult<void> written = writePicture(path, picture); !written)
    {
        return CommandReport::notRun(written.error());
    }

    const std::u8string file = path.lexically_normal().generic_u8string();
    const std::string fileName(file.begin(), file.end());
    CommandReport report;
    report.json = {{"map", (*open)->name},
                   {"file", fileName},
                   {"width", picture.width},
                   {"height", picture.height},
                   {"area", {area->left, area->top, area->right, area->bottom}},
                   {"pixels a cell", picture.cellSize},
                   {"first cell's place", {picture.left, picture.top}},
                   {"names left out", picture.namesLeftOut}};
    report.text =
        std::format("{}: {} by {} pixels, cells {} to {}, {} pixels a cell.\n", fileName, picture.width, picture.height,
                    cellText(area->left, area->top), cellText(area->right, area->bottom), picture.cellSize);

    if (!picture.namesLeftOut.empty())
    {
        std::string names;

        for (const std::string& name : picture.namesLeftOut)
        {
            names += (names.empty() ? "" : ", ") + name;
        }

        report.text += std::format("No room for {}: {}. A smaller area (--at, --size) has more.\n",
                                   counted(picture.namesLeftOut.size(), "name", "names"), names);
    }

    return report;
}
