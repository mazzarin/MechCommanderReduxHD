#include "stdafx.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "MCTestShapes.h"
#include "TestGame.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "lib/MCWorkers.h"
#include "platform/MCDrawBands.h"
#include "platform/MCSoftwareRenderer.h"
#include "vfx/MCVfxFunctions.h"

#include <random>

// Port-only (SPEC-draw-threads.md, the software renderer's half): the world's draws recorded and drawn in bands of rows
// on the game's helpers are the pixels one thread draws, byte for byte.

namespace
{
    using MCKind = MCDrawBands::MCKind;

    /// <summary>A picture of <paramref name="width"/> x <paramref name="height"/> pixels, each its own colour.</summary>
    std::shared_ptr<MCWindow> Picture(int32_t width, int32_t height, uint32_t seed)
    {
        auto window = std::make_shared<MCWindow>();
        window->Pixels = std::make_shared<uint8_t[]>(static_cast<size_t>(width) * static_cast<size_t>(height));
        window->XMax = width - 1;
        window->YMax = height - 1;
        std::mt19937 dice(seed);
        std::ranges::generate(window->Bytes(), [&dice] { return static_cast<uint8_t>(dice()); });
        return window;
    }

    /// <summary>AlphaTable filled with a blend whose every result differs, and put back as it was at the end.</summary>
    class MCAlphaTableForTest
    {
    public:
        MCAlphaTableForTest() : _Was(AlphaTable)
        {
            constexpr uint32_t ColorFactor = 7;
            constexpr uint32_t ScreenFactor = 13;

            for (size_t i = 0; i < AlphaTable.size(); ++i)
            {
                AlphaTable[i] = static_cast<uint8_t>((i >> 8) * ColorFactor + (i & 0xff) * ScreenFactor);
            }
        }

        ~MCAlphaTableForTest() { AlphaTable = _Was; }

        MCAlphaTableForTest(const MCAlphaTableForTest&) = delete;
        MCAlphaTableForTest& operator=(const MCAlphaTableForTest&) = delete;

    private:
        std::array<uint8_t, AlphaColorCount * 256> _Was;
    };

    /// <summary>One run-length row of <paramref name="width"/> pixels: runs of literals and of one colour.</summary>
    void EncodeRow(std::vector<uint8_t>& rows, int32_t width, std::mt19937& dice)
    {
        constexpr int32_t LongestRun = 9;
        int32_t x = 0;

        while (x < width)
        {
            const int32_t count = std::min(width - x, static_cast<int32_t>(dice() % LongestRun) + 1);

            switch (dice() % 3)
            {
                case 0:
                {
                    // Skipped pixels.
                    rows.push_back(1);
                    rows.push_back(static_cast<uint8_t>(count));
                    break;
                }
                case 1:
                {
                    rows.push_back(static_cast<uint8_t>(count << 1 | 1));

                    for (int32_t i = 0; i < count; ++i)
                    {
                        rows.push_back(static_cast<uint8_t>(dice()));
                    }

                    break;
                }
                default:
                {
                    rows.push_back(static_cast<uint8_t>(count << 1));
                    rows.push_back(static_cast<uint8_t>(dice()));
                    break;
                }
            }

            x += count;
        }

        rows.push_back(0);
    }

    /// <summary>A shape table of one frame and the frame's rows.</summary>
    struct MCTestTable
    {
        std::vector<uint8_t> Bytes;
        int32_t Rows = 0;
    };

    /// <summary>A shape table of one frame, <paramref name="width"/> x <paramref name="height"/>, its rows random.</summary>
    MCTestTable ShapeTable(int32_t width, int32_t height, std::mt19937& dice)
    {
        std::vector<uint8_t> rows;

        for (int32_t row = 0; row < height; ++row)
        {
            EncodeRow(rows, width, dice);
        }

        const MCTestShapes::TableFrame frame{0, 0, width, height, rows};
        return MCTestTable{MCTestShapes::FramesTable(std::span(&frame, 1)), height};
    }

    /// <summary>The draws a test makes: each as one thread makes it, on the renderer given.</summary>
    using MCDraws = std::vector<std::function<void(MCRenderer&, MCWindow&)>>;

    /// <summary>
    /// <paramref name="count"/> draws of every kind that splits by rows (and some that don't), placed at random over a
    /// target of <paramref name="width"/> x <paramref name="height"/>, reading <paramref name="tables"/> and
    /// <paramref name="sprite"/>.
    /// </summary>
    MCDraws RandomDraws(int32_t width, int32_t height, int32_t count, std::span<const MCTestTable> tables,
                        std::span<const uint8_t> sprite, int32_t spriteSize, std::mt19937& dice)
    {
        MCDraws draws;
        const auto at = [&dice](int32_t below) { return static_cast<int32_t>(dice() % static_cast<uint32_t>(below)); };
        constexpr int32_t Kinds = 8;
        constexpr std::array Ops{MCShapeOp::Draw,      MCShapeOp::Alpha, MCShapeOp::Xlat,
                                 MCShapeOp::XlatAlpha, MCShapeOp::Fill,  MCShapeOp::XlatFill};
        static const std::array<uint8_t, 256> Xlat = []
        {
            std::array<uint8_t, 256> table{};

            for (size_t i = 0; i < table.size(); ++i)
            {
                table[i] = static_cast<uint8_t>(255 - i);
            }

            return table;
        }();

        for (int32_t i = 0; i < count; ++i)
        {
            switch (at(Kinds))
            {
                case 0:
                case 1:
                case 2:
                {
                    // A run-length shape cut by the pane as the front end cuts it: rows skipped above, columns lo..hi.
                    const MCTestTable& table = tables[static_cast<size_t>(at(static_cast<int32_t>(tables.size())))];
                    const int32_t shapeRows = table.Rows;
                    MCShapeCommand command{};
                    command.ShapeTable = table.Bytes;
                    command.ShapeNum = 0;
                    command.SkipRows = at(std::max(shapeRows / 3, 1));
                    command.Top = at(height);
                    command.Rows = std::min(shapeRows - command.SkipRows, height - command.Top);
                    command.Left = at(width) - width / 4;
                    command.Lo = std::max(0, command.Left + at(4));
                    command.Hi = std::min(width - 1, command.Lo + at(width));
                    command.Op = Ops[static_cast<size_t>(at(static_cast<int32_t>(Ops.size())))];

                    if (command.Op == MCShapeOp::Xlat || command.Op == MCShapeOp::XlatAlpha ||
                        command.Op == MCShapeOp::XlatFill)
                    {
                        command.Table = Xlat;
                    }

                    draws.push_back([command](MCRenderer& renderer, MCWindow& target)
                                    { renderer.Shape(target, command); });
                    break;
                }
                case 3:
                case 4:
                {
                    // A sprite blended, full or half size, mirrored or not, its rows cut at the top.
                    MCAlphaBlitCommand command{};
                    command.Sprite = sprite;
                    command.Pitch = spriteSize;
                    command.FullSize = at(2) == 0;
                    command.Mirror = at(2) == 0;
                    const int32_t step = command.FullSize ? 1 : 2;
                    const int32_t skipped = at(spriteSize / step / 2);
                    command.Rows = (spriteSize / step - skipped) * step;
                    command.Columns = std::min(spriteSize / step, width);
                    command.Left = at(width - command.Columns + 1);
                    command.Top = at(height);
                    command.Rows = std::min(command.Rows, (height - command.Top) * step);
                    command.Offset = static_cast<intptr_t>(skipped) * step * spriteSize;
                    draws.push_back([command](MCRenderer& renderer, MCWindow& target)
                                    { renderer.AlphaBlit(target, command); });
                    break;
                }
                case 5:
                {
                    const MCRect rect{at(width), at(height), 0, 0};
                    const MCRect filled{rect.X0, rect.Y0, rect.X0 + at(width - rect.X0),
                                        rect.Y0 + at(height - rect.Y0)};
                    const auto color = static_cast<uint8_t>(dice());
                    draws.push_back([filled, color](MCRenderer& renderer, MCWindow& target)
                                    { renderer.Clear(target, filled, color); });
                    break;
                }
                case 6:
                {
                    const int32_t x = at(width);
                    const int32_t y = at(height);
                    const auto color = static_cast<uint8_t>(dice());
                    std::vector<uint8_t> row(static_cast<size_t>(at(width - x) + 1));
                    std::ranges::generate(row, [&dice] { return static_cast<uint8_t>(dice()); });
                    draws.push_back(
                        [x, y, color, row](MCRenderer& renderer, MCWindow& target)
                        {
                            renderer.Write(target, x, y, row);
                            renderer.Pixel(target, x, y, color);
                        });
                    break;
                }
                default:
                {
                    // One that doesn't split: a translate over a rectangle, drawn as it comes.
                    const MCRect rect{at(width / 2), at(height / 2), width / 2 + at(width / 2),
                                      height / 2 + at(height / 2)};
                    draws.push_back([rect](MCRenderer& renderer, MCWindow& target)
                                    { renderer.Translate(target, rect, Xlat); });
                    break;
                }
            }
        }

        return draws;
    }
}

/// <summary>
/// Run-length shapes of every op, sprites full and half size and mirrored, fills, rows and pixels, at random over a
/// picture, drawn in bands of every count from one to a row each: the pixels one thread draws, byte for byte; a draw
/// that doesn't split (a translate) drawn as it comes, after the recorded ones before it.
/// </summary>
TEST_CASE("draw bands: shapes, sprites, fills and rows drawn in bands are the one thread's pixels")
{
    if (MCWorkers::Shared().Helpers() == 0)
    {
        return;
    }

    const MCAlphaTableForTest alpha;
    std::mt19937 dice(0x5eed);
    constexpr int32_t Width = 61;
    constexpr int32_t Height = 97;
    constexpr int32_t SpriteSize = 24;
    constexpr int32_t DrawCount = 200;
    std::vector<MCTestTable> tables;

    for (const auto& [width, height] : std::array<std::pair<int32_t, int32_t>, 3>{{{13, 40}, {50, 9}, {70, 120}}})
    {
        tables.push_back(ShapeTable(width, height, dice));
    }

    std::vector<uint8_t> sprite(static_cast<size_t>(SpriteSize) * SpriteSize);
    std::ranges::generate(sprite, [&dice] { return static_cast<uint8_t>(dice()); });
    const MCDraws draws = RandomDraws(Width, Height, DrawCount, tables, sprite, SpriteSize, dice);
    const std::shared_ptr<MCWindow> once = Picture(Width, Height, 1);

    for (const auto& draw : draws)
    {
        draw(MCSoftwareRenderer::Instance(), *once);
    }

    for (const size_t bands : {size_t{1}, size_t{2}, size_t{3}, size_t{7}, size_t{16}, size_t{Height}})
    {
        MCDrawBands::SetMostBands(bands);
        MCDrawBands::ResetCounts();
        const std::shared_ptr<MCWindow> banded = Picture(Width, Height, 1);

        {
            const MCDrawBands recording(banded);

            for (const auto& draw : draws)
            {
                draw(MCRenderer::For(*banded), *banded);
            }
        }

        const MCDrawBands::MCCounts& counts = MCDrawBands::Counts();
        CHECK(counts.Recorders == 1);
        CHECK(counts.Recorded[static_cast<size_t>(MCKind::Shape)] > 0);
        CHECK(counts.Recorded[static_cast<size_t>(MCKind::AlphaBlit)] > 0);
        CHECK(counts.Drawn[static_cast<size_t>(MCKind::Translate)] > 0);
        CHECK(counts.Runs > 1);

        if (!std::ranges::equal(banded->Bytes(), once->Bytes()))
        {
            FAIL_CHECK(std::format("{} bands drew other pixels than one thread", bands));
        }
    }

    MCDrawBands::SetMostBands(0);
}

/// <summary>
/// A draw into another picture that reads the recorded one (a copy of it) sees what was recorded before it drawn: the
/// recorded draws are drawn first. A shape transform (filled as it's recorded) and a shape's draw into another picture
/// go on as they come.
/// </summary>
TEST_CASE("draw bands: a copy out of the picture recorded sees the draws recorded before it")
{
    if (MCWorkers::Shared().Helpers() == 0)
    {
        return;
    }

    constexpr int32_t Width = 40;
    constexpr int32_t Height = 64;
    constexpr uint8_t Filled = 0x42;
    const std::shared_ptr<MCWindow> world = Picture(Width, Height, 2);
    const std::shared_ptr<MCWindow> other = Picture(Width, Height, 3);
    MCDrawBands::ResetCounts();

    {
        const MCDrawBands recording(world);
        MCRenderer::For(*world).Clear(*world, MCRect{0, 0, Width - 1, Height - 1}, Filled);
        CHECK(MCDrawBands::Counts().Runs == 0);
        const MCCopyCommand copy{*world, MCRect{0, 0, Width - 1, Height - 1}, 0, 0, false, 0, true, true};
        MCRenderer::For(*other).Copy(*other, copy);
        CHECK(MCDrawBands::Counts().Reads == 1);
        CHECK(MCDrawBands::Counts().Runs == 1);
    }

    CHECK(std::ranges::all_of(other->Bytes(), [](uint8_t pixel) { return pixel == Filled; }));
}

namespace
{
    /// <summary>
    /// Plays the busy battle (burning tanks, explosions, jumps) with the camera on it, with every run of bands checked
    /// against the one thread's draw (MCDrawBands::CheckBands): none differ, and the battle's sprites were drawn in bands.
    /// </summary>
    void BattleDrawnInBands(int width, int height)
    {
        using namespace MCBusyBattle;

        if (!MCTestGame::Available() || MCWorkers::Shared().Helpers() == 0)
        {
            return;
        }

        // The software renderer draws the world, as where there's no GPU renderer.
        MCRenderer::RequestGpuDrawing(MCGpuDrawing::Off);
        MCTestGame::BootOptions.WindowWidth = width;
        MCTestGame::BootOptions.WindowHeight = height;
        REQUIRE(MCTestGame::StartMission(StageSegment));
        REQUIRE(MCRenderer::GpuDrawing() == MCGpuDrawing::Off);
        MCDrawBands::CheckBands(true);
        MCDrawBands::ResetCounts();

        for (int32_t turn = 0; turn < StageTurns; turn++)
        {
            Stage(turn);
            ActiveMainCamera()->SetPosition(InView(turn));
            MCTestGame::RunFrame(TurnSeconds);
        }

        MCDrawBands::CheckBands(false);
        const MCDrawBands::MCCounts& counts = MCDrawBands::Counts();
        std::cout << std::format("  {} recorders, {} runs ({} bands), {} checked, {} differed, {} reads, {} changes\n",
                                 counts.Recorders, counts.Runs, counts.Bands, counts.Checked, counts.Differed,
                                 counts.Reads, counts.Changed);

        for (size_t kind = 0; kind < static_cast<size_t>(MCKind::Count); ++kind)
        {
            if (counts.Recorded[kind] != 0 || counts.Drawn[kind] != 0 || counts.Elsewhere[kind] != 0)
            {
                std::cout << std::format("  {}: {} recorded, {} drawn as they came, {} drawn elsewhere\n",
                                         MCDrawBands::KindName(static_cast<MCKind>(kind)), counts.Recorded[kind],
                                         counts.Drawn[kind], counts.Elsewhere[kind]);
            }
        }

        CHECK(counts.Recorders >= static_cast<uint64_t>(StageTurns));
        CHECK(counts.Recorded[static_cast<size_t>(MCKind::Shape)] > 0);
        CHECK(counts.Checked >= counts.Recorders);
        CHECK(counts.Differed == 0);
        CHECK(counts.Changed == 0);
    }
}

TEST_CASE_ISOLATED("draw bands: the busy battle's world drawn in bands is the one thread's, every run")
{
    BattleDrawnInBands(0, 0);
}

TEST_CASE_ISOLATED("draw bands: the busy battle in a large window drawn in bands is the one thread's, every run")
{
    BattleDrawnInBands(MCTestGame::LargeWindowWidth, MCTestGame::LargeWindowHeight);
}
