#include "stdafx.h"
#include "MapEditor.h"
#include "EditorMap.h"
#include "EditorTile.h"
#include "GroundTools.h"
#include "MapOverlay.h"
#include "OverlayTools.h"
#include "TileLibrary.h"
#include "ToolFactory.h"

#include <format>
#include <ranges>

// MapEditor's changes to the ground: paint, height, and what's laid on it.

namespace
{
    /// <summary>The most tiles one path goes over.</summary>
    constexpr size_t PATH_TILES_MOST = 4096;

    /// <summary>"4", or "4 to 6".</summary>
    std::string rangeText(int32_t low, int32_t high)
    {
        return low == high ? std::format("{}", low) : std::format("{} to {}", low, high);
    }

    /// <summary>A tile's first cell, as a sentence names it.</summary>
    std::string tileText(const POINT& tile)
    {
        return cellText(tile.x * MAP_CELLS_PER_TILE, tile.y * MAP_CELLS_PER_TILE);
    }

    /// <summary>"36 tiles of Grass", and what's said when some of those asked for stayed as they were.</summary>
    std::string tilesDone(size_t done, size_t asked, const std::string& what, std::string_view why)
    {
        std::string text = std::format("{} of {}", counted(done, "tile", "tiles"), what);

        if (done < asked)
        {
            text += std::format("; {} stayed as {}: {}", counted(asked - done, "tile", "tiles"),
                                asked - done == 1 ? "it was" : "they were", why);
        }

        return text;
    }

    bool hasLaid(const EditorTile& tile, int32_t kind)
    {
        return tile.overlay != nullptr && std::ranges::contains(tile.overlay->kinds, kind);
    }

    /// <summary>Whether a kind goes on the ground alone: a bridge is what goes over water.</summary>
    bool needsDryGround(int32_t kind)
    {
        return kind != OVERLAY_BRIDGE;
    }

    /// <summary>The tiles a path goes over, each beside the one before: roads and walls join by their sides.</summary>
    std::vector<POINT> tilesAlong(const std::vector<MCMapCell>& path)
    {
        std::vector<POINT> tiles = {tileOf(path.front())};

        for (const MCMapCell& cell : path)
        {
            const POINT to = tileOf(cell);
            POINT at = tiles.back();
            const LONG across = std::abs(to.x - at.x);
            const LONG down = std::abs(to.y - at.y);

            for (LONG x = 0, y = 0; x < across || y < down;)
            {
                // Whichever way is less far along: the steps of a slanted line.
                if (y >= down || (x < across && (2 * x + 1) * down <= (2 * y + 1) * across))
                {
                    at.x += to.x > at.x ? 1 : -1;
                    x++;
                }
                else
                {
                    at.y += to.y > at.y ? 1 : -1;
                    y++;
                }

                tiles.push_back(at);
            }
        }

        return tiles;
    }

    /// <summary>
    /// A path that ends where it starts, from a tile it goes straight through: the tool gives its first tile a
    /// straight piece, which would stick out of a corner.
    /// </summary>
    std::vector<POINT> fromStraight(std::vector<POINT> tiles)
    {
        const auto isSame = [](const POINT& a, const POINT& b) { return a.x == b.x && a.y == b.y; };

        if (tiles.size() <= 2 || !isSame(tiles.front(), tiles.back()))
        {
            return tiles;
        }

        tiles.pop_back();

        for (size_t i = 0; i < tiles.size(); i++)
        {
            const POINT& before = tiles[(i + tiles.size() - 1) % tiles.size()];
            const POINT& after = tiles[(i + 1) % tiles.size()];

            if (std::abs(after.x - before.x) == 2 || std::abs(after.y - before.y) == 2)
            {
                std::ranges::rotate(tiles, tiles.begin() + static_cast<ptrdiff_t>(i));
                break;
            }
        }

        return tiles;
    }
}

CommandResult<std::string> MapEditor::paint(const MapEdit& edit)
{
    const auto piece = std::ranges::find_if(_palette.terrains, [&edit](const Piece& known)
                                            { return trimmedName(known.name) == edit.what; });
    const auto texture = static_cast<uint8_t>(piece->art.kind);
    const std::vector<POINT> asked = tilesOf(*edit.area);
    std::string_view why;
    const auto takes = [&](const POINT& tile)
    {
        switch (texture)
        {
            case TEXTURE_WATER:
            {
                why = "something stands there";
                return WaterTool::tileClear(_map, tile.x, tile.y);
            }
            case TEXTURE_CONC:
            case TEXTURE_CROP:
            {
                why = "it can't go on water, trees or forest";
                return ConcreteTool::canLay(_map, tile.x, tile.y);
            }
            case TEXTURE_MOUN:
            {
                why = "it can't go on the lowest ground or beside water";
                return TextureTool::mountainFits(_map, tile.x, tile.y, true);
            }
            case TEXTURE_CLIFF:
            {
                why = "it can't go on water";
                return !hasWater(tileAt(tile));
            }
            default:
            {
                why = "water stays water until its ground is raised";
                return !std::ranges::all_of(tileAt(tile).elevations, [](int32_t height) { return height == 0; });
            }
        }
    };

    std::vector<POINT> tiles;
    std::ranges::copy_if(asked, std::back_inserter(tiles), takes);

    if (tiles.empty())
    {
        return std::unexpected(std::format("{} can't be painted there: {}.", edit.what, why));
    }

    const std::unique_ptr<BrushTool> tool(makePaletteTool(piece->command, piece->data));
    use(*tool, tiles);
    const auto done = static_cast<size_t>(
        std::ranges::count_if(asked, [&](const POINT& tile) { return groundOf(tileAt(tile)) == texture; }));

    if (done == 0)
    {
        return std::unexpected(std::format("the ground there doesn't take {}.", edit.what));
    }

    return tilesDone(done, asked.size(), edit.what, done < tiles.size() ? "the ground there doesn't take it" : why);
}

CommandResult<std::string> MapEditor::layOver(const MapEdit& edit)
{
    const Piece& piece =
        overlayPiece(edit.what, edit.area->right - edit.area->left > edit.area->bottom - edit.area->top);
    const int32_t kind = piece.art.kind;
    const std::vector<POINT> asked = tilesOf(*edit.area);
    std::vector<POINT> tiles;
    std::ranges::copy_if(asked, std::back_inserter(tiles),
                         [&](const POINT& tile) { return !needsDryGround(kind) || !hasWater(tileAt(tile)); });

    if (tiles.empty())
    {
        return std::unexpected(std::format("{} can't be laid on water.", edit.what));
    }

    const std::unique_ptr<BrushTool> tool(makePaletteTool(piece.command, 0));
    use(*tool, tiles);
    const auto done = static_cast<size_t>(
        std::ranges::count_if(asked, [&](const POINT& tile) { return hasLaid(tileAt(tile), kind); }));

    if (done == 0)
    {
        return std::unexpected(std::format("the ground there doesn't take {}.", edit.what));
    }

    return tilesDone(done, asked.size(), edit.what,
                     done < tiles.size() ? "the ground there doesn't take it" : "it can't be laid on water");
}

CommandResult<std::string> MapEditor::layAlong(const MapEdit& edit)
{
    const std::vector<POINT> tiles = fromStraight(tilesAlong(edit.path));
    const bool across = std::ranges::any_of(tiles, [&](const POINT& tile) { return tile.x != tiles[0].x; });
    const bool down = std::ranges::any_of(tiles, [&](const POINT& tile) { return tile.y != tiles[0].y; });
    const Piece& piece = overlayPiece(edit.what, across);
    const int32_t kind = piece.art.kind;

    if (tiles.size() > PATH_TILES_MOST)
    {
        return std::unexpected(
            std::format("a path goes over {} tiles at most, and this one is {}.", PATH_TILES_MOST, tiles.size()));
    }

    if (kind == OVERLAY_BRIDGE && across && down)
    {
        return std::unexpected("a bridge is straight: along the columns, or down the rows.");
    }

    if (needsDryGround(kind))
    {
        const auto wet = std::ranges::find_if(tiles, [&](const POINT& tile) { return hasWater(tileAt(tile)); });

        if (wet != tiles.end())
        {
            return std::unexpected(std::format("there's water at {}, and {} can't be laid on it. Lay {} there.",
                                               tileText(*wet), edit.what, laidName(OVERLAY_BRIDGE)));
        }
    }

    // One use of the tool, a tile after another, as a drag of the mouse is.
    const std::unique_ptr<BrushTool> tool(makePaletteTool(piece.command, 0));
    tool->begin(_map);

    for (const POINT& tile : tiles)
    {
        select({tile});
        static_cast<void>(tool->applyToSelection(_map, 0));
    }

    const std::unique_ptr<EditorAction> undo(tool->end());

    if (const auto bare = std::ranges::find_if(tiles, [&](const POINT& tile) { return !hasLaid(tileAt(tile), kind); });
        bare != tiles.end())
    {
        return std::unexpected(
            std::format("the ground at {} doesn't take {}. Flatten it first.", tileText(*bare), edit.what));
    }

    return std::format("{} of {}", counted(tiles.size(), "tile", "tiles"), edit.what);
}

CommandResult<std::string> MapEditor::plantForest(const MapEdit& edit)
{
    const std::vector<POINT> asked = tilesOf(*edit.area);
    constexpr std::string_view WHY = "forest can't go on water, concrete, crops or roads, or where something "
                                     "stands";
    std::vector<POINT> tiles;
    std::ranges::copy_if(asked, std::back_inserter(tiles),
                         [&](const POINT& tile) { return ForestTool::canPlant(_map, tile.x, tile.y); });

    if (tiles.empty())
    {
        return std::unexpected(std::format("{}.", WHY));
    }

    ForestTool tool;
    use(tool, tiles);
    const auto done = static_cast<size_t>(
        std::ranges::count_if(asked, [&](const POINT& tile) { return hasLaid(tileAt(tile), OVERLAY_FOREST); }));
    return tilesDone(done, asked.size(), std::string(MapEditWord::Forest), WHY);
}

CommandResult<std::string> MapEditor::shape(const MapEdit& edit)
{
    select(tilesOf(*edit.area));
    const auto heightAt = [this](const POINT& vertex) { return _map.vertexElevation(vertex.x, vertex.y); };
    // The tools go through the selected corners, and a use of one may change them.
    const std::vector<POINT> vertices(_map.selectedVertices.begin(), _map.selectedVertices.end());
    const auto [low, high] = std::ranges::minmax(vertices | std::views::transform(heightAt));

    if (edit.kind == MapEditKind::Raise && (low + edit.number < 0 || high + edit.number > EDIT_HEIGHT_MOST))
    {
        return std::unexpected(std::format("the ground there is {} high, and {} would take it past {}.",
                                           rangeText(low, high), edit.number, edit.number < 0 ? 0 : EDIT_HEIGHT_MOST));
    }

    VertexTool tool(1, TEXTURE_NONE, true, 0);
    tool.begin(_map);
    int32_t wanted = edit.number;

    if (edit.kind == MapEditKind::Raise)
    {
        for (int32_t step = 0; step < std::abs(edit.number); step++)
        {
            tool.applyToSelection(_map, edit.number < 0 ? -1 : 1);
        }
    }
    else
    {
        if (edit.kind == MapEditKind::Flatten)
        {
            int32_t sum = 0;
            std::ranges::for_each(vertices, [&](const POINT& vertex) { sum += heightAt(vertex); });
            wanted = sum / static_cast<int32_t>(vertices.size());
        }

        tool.setSelectedElevation(_map, wanted);
    }

    const std::unique_ptr<EditorAction> undo(tool.end());
    const auto [newLow, newHigh] = std::ranges::minmax(vertices | std::views::transform(heightAt));

    if (edit.kind != MapEditKind::Raise && (newLow != wanted || newHigh != wanted))
    {
        return std::unexpected(std::format("the ground there can't all be {} high.", wanted));
    }

    return std::format("the ground is {} high there", rangeText(newLow, newHigh));
}

const Piece& MapEditor::overlayPiece(const std::string& name, bool across) const
{
    const auto named = [&](const std::string& wanted)
    {
        return std::ranges::find_if(_palette.overlays,
                                    [&wanted](const Piece& known) { return trimmedName(known.name) == wanted; });
    };

    const auto piece = named(name);
    // A bridge by its name alone: the first goes down the map's rows, the second along its columns.
    return piece != _palette.overlays.end() ? *piece : *named(name + (across ? " 2" : " 1"));
}
