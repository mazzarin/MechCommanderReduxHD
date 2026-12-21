#include "stdafx.h"
#include "terrain/MCVertex.h"
#include "ai/MCMoveSystem.h"
#include "camera/MCCamera.h"
#include "color/MCPalette.h"
#include "engine/MCByteFlag.h"
#include "engine/MCElementBuffer.h"
#include "engine/MCLineElement.h"
#include "lib/MCFatal.h"
#include "mission/MCScenario.h"
#include "object/MCForces.h"
#include "terrain/MCMapBlockManager.h"
#include "terrain/MCTerrain.h"
#include "terrain/MCTerrainTiles.h"
#include "vfx/MCVfx.h"
#include "vfx/MCVfxFunctions.h"

namespace
{
    /// <summary>Tile number of the first mine tile (by the corners' relative elevations).</summary>
    constexpr int32_t MineTileBase = 0xed1;

    /// <summary>The data of the cached terrain tile <paramref name="tileNum"/> of the main camera's tile set (empty for
    /// none).</summary>
    std::span<const uint8_t> LookupTile(int32_t tileNum)
    {
        return Terrain()->Tiles->Lookup(tileNum);
    }

    /// <summary>How many of the block's corners the home team sees this frame (<paramref name="visibleBits"/>).</summary>
    uint32_t CountVisibleCorners(const MCTerrainBlock& block, std::span<const MCVertex> grid,
                                 const MCByteFlag& visibleBits)
    {
        uint32_t visibleCount = 0;

        for (const uint32_t corner : block.Vertices)
        {
            const MCVertex& vertex = grid[corner];
            const auto row = static_cast<uint32_t>(static_cast<int32_t>(vertex.PosTile) >> 16);
            const uint32_t col = vertex.PosTile & 0xffff;

            if (visibleBits.GetFlag(row, col))
            {
                visibleCount++;
            }

            // The original also reads the home team's seen bits here, into a table nothing reads.
        }

        return visibleCount;
    }

    /// <summary>The number of the block's corners that project outside the pane.</summary>
    uint32_t CountClipped(const MCTerrainBlock& block, std::span<const MCVertex> grid)
    {
        uint32_t clippedCount = 0;

        for (const uint32_t corner : block.Vertices)
        {
            clippedCount += grid[corner].Clipped ? 1 : 0;
        }

        return clippedCount;
    }

    /// <summary>
    /// Draws a fast-shape overlay tile at the block's top-left vertex.
    /// </summary>
    /// <returns>False when the tile's data isn't a fast-shape table (the caller then stops drawing).</returns>
    bool DrawOverlayShape(std::span<const uint8_t> tile, const MCVertex& topLeft,
                          std::optional<MCColorTable> hazePalette)
    {
        if (tile.empty())
        {
            return true;
        }

        int32_t tag = 0;
        std::memcpy(&tag, tile.data(), sizeof(tag));

        if (tag != FastShapeTag)
        {
            return false;
        }

        FastShapeDraw(*GlobalPane, tile, 0, topLeft.Px, topLeft.Py, hazePalette);
        return true;
    }

    /// <summary>The tile number of the mine tile matching the block's corner elevations.</summary>
    int32_t MineTileOf(const MCTerrainBlock& block, std::span<const MCVertex> grid, const MCMapBlockManager& cache)
    {
        const auto elevation = [&](size_t corner)
        { return cache.Vertex(grid[block.Vertices[corner]].MapVertex).Elevation; };
        return MCMineTileNumber(elevation(0), elevation(1), elevation(2), elevation(3));
    }

    /// <summary>Draws the mine tile matching the block's corner elevations.</summary>
    /// <returns>False when a tile's data isn't a fast-shape table.</returns>
    bool DrawMineTile(const MCTerrainBlock& block, std::span<const MCVertex> grid, const MCMapBlockManager& cache,
                      std::optional<MCColorTable> hazePalette)
    {
        return DrawOverlayShape(LookupTile(MineTileOf(block, grid, cache)), grid[block.Vertices[0]], hazePalette);
    }

    /// <summary>Port-only: the map tile under the block's top-left vertex (the mines' word), when it is on the map.</summary>
    std::optional<size_t> MapTileUnder(const MCVertex& topLeft)
    {
        const int32_t col = (topLeft.BlockNum % MCTerrain::BlocksMapSide) * MCTerrain::VerticesBlockSide +
                            topLeft.VertexNum % MCTerrain::VerticesBlockSide;
        const int32_t row = (topLeft.BlockNum / MCTerrain::BlocksMapSide) * MCTerrain::VerticesBlockSide +
                            topLeft.VertexNum / MCTerrain::VerticesBlockSide;

        if (row < 0 || row >= GameMap().Height || col < 0 || col >= GameMap().Width)
        {
            return std::nullopt;
        }

        return static_cast<size_t>(GameMap().Width) * static_cast<size_t>(row) + static_cast<size_t>(col);
    }

    /// <summary>The smallest box holding both boxes (inclusive; an empty one, X1 &lt; X0, adds nothing).</summary>
    MCRect Union(const MCRect& a, const MCRect& b)
    {
        if (a.X1 < a.X0 || a.Y1 < a.Y0)
        {
            return b;
        }

        if (b.X1 < b.X0 || b.Y1 < b.Y0)
        {
            return a;
        }

        return MCRect{std::min(a.X0, b.X0), std::min(a.Y0, b.Y0), std::max(a.X1, b.X1), std::max(a.Y1, b.Y1)};
    }

    /// <summary>
    /// Port-only: the box a terrain tile's pixels fall in, drawn with its hot spot at (<paramref name="x"/>,
    /// <paramref name="y"/>) on a pane at the window's corner: VfxNTileDraw's place, its rows, and its spans' columns up to
    /// its stated width (which the retail tiles reach, one past their box: VfxTileFits).
    /// </summary>
    MCRect TileBox(std::span<const uint8_t> tile, int32_t x, int32_t y)
    {
        constexpr size_t HeaderBytes = 4;

        if (tile.size() < HeaderBytes)
        {
            return MCRect{0, 0, -1, -1};
        }

        const int32_t left = x - tile[0];
        const int32_t top = y - tile[1];
        return MCRect{left, top, left + tile[3], top + tile[2] - 1};
    }

    /// <summary>
    /// Port-only: the box a fast shape's pixels fall in, drawn by FastShapeDraw with its hot spot at
    /// (<paramref name="x"/>, <paramref name="y"/>) on a pane at the window's corner: its rows, each covering its width
    /// and one more; none when its header lies outside the data.
    /// </summary>
    std::optional<MCRect> FastShapeBox(std::span<const uint8_t> table, int32_t x, int32_t y)
    {
        // The first shape's offset, and in the shape its hot spot (two int16) and its height and width (two uint16).
        constexpr size_t FirstShapeAt = 8;
        constexpr size_t HotSpotAt = 4;
        constexpr size_t SizeAt = 8;
        constexpr size_t HeaderBytes = 12;
        constexpr uint32_t HalfBits = 16;
        constexpr uint32_t HalfMask = 0xffff;

        if (table.size() < FirstShapeAt + sizeof(int32_t))
        {
            return std::nullopt;
        }

        int32_t offset = 0;
        std::memcpy(&offset, table.data() + FirstShapeAt, sizeof(offset));

        if (offset < 0 || static_cast<size_t>(offset) + HeaderBytes > table.size())
        {
            return std::nullopt;
        }

        const std::span<const uint8_t> shape = table.subspan(static_cast<size_t>(offset));
        int16_t hotX = 0;
        int16_t hotY = 0;
        std::memcpy(&hotX, shape.data() + HotSpotAt, sizeof(hotX));
        std::memcpy(&hotY, shape.data() + HotSpotAt + sizeof(hotX), sizeof(hotY));
        uint32_t dims = 0;
        std::memcpy(&dims, shape.data() + SizeAt, sizeof(dims));
        const auto height = static_cast<int32_t>(dims & HalfMask);
        const auto width = static_cast<int32_t>(dims >> HalfBits);
        const int32_t left = x - hotX;
        const int32_t top = y - hotY;
        return MCRect{left, top, left + width, top + height - 1};
    }
}

auto MCTerrainMineView(uint32_t overlay, bool playingInnerSphere, bool godMode) -> MCMineView
{
    const uint32_t clanMine = (overlay >> 13) & 3;
    const uint32_t innerSphereMine = (overlay >> 11) & 3;
    MCMineView view;
    view.InnerSphereMine = playingInnerSphere && innerSphereMine == 2;
    view.ClanMine = (!playingInnerSphere || godMode) && clanMine == 2;
    // Under a shown Clan mine only the Inner Sphere's state can make a crater (the Clans' is "laid" there).
    view.Crater = view.ClanMine ? innerSphereMine == 3 : (clanMine == 3 || innerSphereMine == 3);
    return view;
}

auto MCMineTileNumber(uint32_t e0, uint32_t e1, uint32_t e2, uint32_t e3) -> int32_t
{
    const uint32_t lowest = std::min({e0, e1, e2, e3});
    return static_cast<int32_t>(((e0 * 3 + e1) * 3 + e2) * 3 + e3) - static_cast<int32_t>(lowest) * 0x28 + MineTileBase;
}

std::optional<MCColorTable> MCTerrainHazePalette(int32_t hazeFactor, uint32_t visibleCount)
{
    const int32_t hazed = Eye()->HazeInc * static_cast<int32_t>(visibleCount) + hazeFactor;
    const int32_t hazeLevel = (hazeFactor < 0 && hazed > 0) ? 0 : hazed;
    return GamePalette().GetHazePalette(hazeLevel);
}

auto MCTerrainBlock::Draw(std::span<MCVertex> grid, const MCMapBlockManager& cache, int32_t hazeFactor) -> void
{
    const MCVertex& topLeft = grid[Vertices[0]];
    uint32_t redrawCount = 0;

    for (const uint32_t corner : Vertices)
    {
        redrawCount += grid[corner].Redraw ? 1 : 0;
    }

    if (CountClipped(*this, grid) == 4)
    {
        return;
    }

    MCTileXlat xlat;
    uint32_t visibleCount = 0;

    if (hazeFactor != AllBlackHaze)
    {
        visibleCount = CountVisibleCorners(*this, grid, Terrain()->HomeVisibleBits());

        if (visibleCount != LastVisibleCount)
        {
            redrawCount++;

            for (const uint32_t corner : Vertices)
            {
                grid[corner].EdgeRedraw = true;
            }
        }

        if (visibleCount != 4)
        {
            xlat.Table = MCTerrainHazePalette(hazeFactor, visibleCount);
        }
    }

    // Unseen blocks (and the "all black" factor) are filled black.
    if (hazeFactor == AllBlackHaze || visibleCount == 0)
    {
        xlat.Fill = true;
    }

    const int32_t textureData = cache.Vertex(topLeft.MapVertex).TextureData;
    const std::span<const uint8_t> terrainTile = textureData < 0 ? std::span<const uint8_t>() : LookupTile(textureData);

    if (!terrainTile.empty() && redrawCount != 0)
    {
        VfxNTileDraw(*GlobalPane, terrainTile, topLeft.Px, topLeft.Py, xlat);
    }
}

auto MCTerrainBlock::DrawOverlay(std::span<MCVertex> grid, const MCMapBlockManager& cache, int32_t hazeFactor) -> void
{
    const MCVertex& topLeft = grid[Vertices[0]];

    if (CountClipped(*this, grid) == 4 || hazeFactor == AllBlackHaze)
    {
        return;
    }

    const uint32_t visibleCount = CountVisibleCorners(*this, grid, Terrain()->HomeVisibleBits());
    LastVisibleCount = static_cast<uint8_t>(visibleCount);
    std::optional<MCColorTable> hazePalette;

    if (visibleCount != 4)
    {
        hazePalette = MCTerrainHazePalette(hazeFactor, visibleCount);
    }

    if (visibleCount == 0)
    {
        return;
    }

    const int32_t overlayData = cache.Vertex(topLeft.MapVertex).OverlayData;
    const std::span<const uint8_t> overlay = overlayData < 0 ? std::span<const uint8_t>() : LookupTile(overlayData);

    if (!DrawOverlayShape(overlay, topLeft, hazePalette))
    {
        return;
    }

    // Mines: the map tile's overlay word holds the Inner Sphere's (bits 11-12) and the Clans' (bits 13-14) mine
    // state; 2 = a known mine, 3 = an exploded one.
    const int32_t col = (topLeft.BlockNum % MCTerrain::BlocksMapSide) * MCTerrain::VerticesBlockSide +
                        topLeft.VertexNum % MCTerrain::VerticesBlockSide;
    const int32_t row = (topLeft.BlockNum / MCTerrain::BlocksMapSide) * MCTerrain::VerticesBlockSide +
                        topLeft.VertexNum / MCTerrain::VerticesBlockSide;
    const int ok = (row >= 0 && row < GameMap().Height && col >= 0 && col < GameMap().Width) ? 1 : 0;
    Assert(ok, 0, " bldng MapTile Out of Bounds ");
    const MCMineView mines = MCTerrainMineView(GameMap().Map[GameMap().Width * row + col].Overlay,
                                               HomeTeam() == InnerSphereTeam(), Scenario()->GodMode != 0);

    if (mines.InnerSphereMine && !DrawMineTile(*this, grid, cache, hazePalette))
    {
        return;
    }

    if (mines.ClanMine && !DrawMineTile(*this, grid, cache, hazePalette))
    {
        return;
    }

    if (mines.Crater)
    {
        DrawOverlayShape(LookupTile(MCMineCraterTile), topLeft, hazePalette);
    }
}

auto MCQuadScene::Now() -> MCQuadScene
{
    const std::shared_ptr<MCTerrain> terrain = Terrain();
    return MCQuadScene{.VisibleBits = terrain->HomeVisibleBits(),
                       .Tiles = *terrain->Tiles,
                       .PlayingInnerSphere = HomeTeam() == InnerSphereTeam(),
                       .GodMode = Scenario()->GodMode != 0};
}

auto MCTerrainBlock::Look(std::span<const MCVertex> grid, const MCMapBlockManager& cache, int32_t hazeFactor,
                          const MCQuadScene& scene) const -> MCQuadLook
{
    // Draw and DrawOverlay's choices, in their order, drawing nothing.
    MCQuadLook look;

    if (CountClipped(*this, grid) == 4)
    {
        return look;
    }

    const MCVertex& topLeft = grid[Vertices[0]];
    const MCPrecompVertex& corner = cache.Vertex(topLeft.MapVertex);
    const bool allBlack = hazeFactor == AllBlackHaze;
    const uint32_t visibleCount = allBlack ? 0 : CountVisibleCorners(*this, grid, scene.VisibleBits);
    const auto lookup = [&scene](int32_t tileNum) { return scene.Tiles.Lookup(tileNum); };
    look.Drawn = true;
    look.X = topLeft.Px;
    look.Y = topLeft.Py;
    look.Shows.Texture = corner.TextureData;
    look.Shows.Visible = allBlack ? MCQuadLook::AllBlack : static_cast<uint8_t>(visibleCount);

    if (corner.TextureData >= 0)
    {
        // VfxNTileDraw passes over a tile with left <= the pane's left - width, though its last column reaches the pane
        // when the two are equal.
        const MCRect tile = TileBox(lookup(corner.TextureData), topLeft.Px, topLeft.Py);
        look.Shows.PassedOver = tile.X1 == 0;
        look.Tile = look.Shows.PassedOver ? MCRect{0, 0, -1, -1} : tile;
    }

    if (allBlack || visibleCount == 0)
    {
        return look;
    }

    // A shape adds its box; one not a fast shape stops the overlay's drawing, as DrawOverlayShape's false does.
    const auto add = [&look, &topLeft](std::span<const uint8_t> shape)
    {
        if (shape.empty())
        {
            return true;
        }

        int32_t tag = 0;

        if (shape.size() < sizeof(tag))
        {
            return false;
        }

        std::memcpy(&tag, shape.data(), sizeof(tag));

        if (tag != FastShapeTag)
        {
            return false;
        }

        // A shape whose header can't be read could draw anywhere: the whole pane.
        constexpr MCRect Anywhere{INT32_MIN / 2, INT32_MIN / 2, INT32_MAX / 2, INT32_MAX / 2};
        look.Overlays = Union(look.Overlays, FastShapeBox(shape, topLeft.Px, topLeft.Py).value_or(Anywhere));
        return true;
    };

    look.Shows.Overlay = corner.OverlayData;

    if (!add(corner.OverlayData < 0 ? std::span<const uint8_t>() : lookup(corner.OverlayData)))
    {
        return look;
    }

    const std::optional<size_t> mapTile = MapTileUnder(topLeft);

    if (!mapTile.has_value())
    {
        return look;
    }

    const MCMineView mines =
        MCTerrainMineView(GameMap().Map[*mapTile].Overlay, scene.PlayingInnerSphere, scene.GodMode);
    look.Shows.Mines =
        static_cast<uint8_t>((mines.InnerSphereMine ? MCQuadLook::InnerSphereMine : 0) |
                             (mines.ClanMine ? MCQuadLook::ClanMine : 0) | (mines.Crater ? MCQuadLook::Crater : 0));
    const std::span<const uint8_t> mineTile =
        mines.InnerSphereMine || mines.ClanMine ? lookup(MineTileOf(*this, grid, cache)) : std::span<const uint8_t>();

    if (mines.InnerSphereMine && !add(mineTile))
    {
        return look;
    }

    if (mines.ClanMine && !add(mineTile))
    {
        return look;
    }

    if (mines.Crater)
    {
        add(lookup(MCMineCraterTile));
    }

    return look;
}

auto MCTerrainBlock::DrawLine(std::span<const MCVertex> grid, int32_t color) const -> void
{
    if (CountClipped(*this, grid) == 4)
    {
        return;
    }

    // Every edge is drawn at the top-left vertex's depth.
    const int32_t depth = grid[Vertices[0]].Py;

    for (size_t edge = 0; edge < 4; edge++)
    {
        const MCVertex& from = grid[Vertices[edge]];
        const MCVertex& to = grid[Vertices[(edge + 1) & 3]];
        MCVector2D start(static_cast<float>(from.Px), static_cast<float>(from.Py));
        MCVector2D end(static_cast<float>(to.Px), static_cast<float>(to.Py));
        ElementList().Add(ElementList().Make<MCLineElement>(start, end, color, std::nullopt, depth, -1));
    }
}
