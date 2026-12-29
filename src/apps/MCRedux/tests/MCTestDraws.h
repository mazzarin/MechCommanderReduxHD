#pragma once
#include "MCTestShapes.h"
#include "platform/MCRenderer.h"
#include "vfx/MCVfxFunctions.h"

#include <random>

/// <summary>
/// Random draws of every kind the game makes, for the tests of what the software renderer keeps from frame to frame (the
/// screen, KeptScreenTests.cpp; the world, KeptWorldTests.cpp): each made alike on the kept picture and on one drawn whole.
/// </summary>
namespace MCTestDraws
{
    /// <summary>The size of the window the draws are made for.</summary>
    constexpr int32_t ScreenWidth = 300;
    constexpr int32_t ScreenHeight = 200;
    constexpr int32_t TableSize = 256;
    /// <summary>
    /// The bits of a colour the test's tables and blend turn: laid over each other however often, they make one of 32
    /// tables, so the op tables' rows never run out (which a test of its own sees to).
    /// </summary>
    constexpr size_t TurnedBits = 5;
    /// <summary>The colour the test's ellipses and bars are blended with.</summary>
    constexpr int32_t BlendedColor = AlphaColorCount - 1;

    /// <summary>A number from 0 to <paramref name="most"/>.</summary>
    inline int32_t UpTo(std::mt19937& dice, int32_t most)
    {
        return static_cast<int32_t>(dice() % static_cast<uint32_t>(most + 1));
    }

    inline std::vector<uint8_t> SomeBytes(size_t count, std::mt19937& dice)
    {
        std::vector<uint8_t> bytes(count);
        std::ranges::generate(bytes, [&dice] { return static_cast<uint8_t>(dice()); });
        return bytes;
    }

    /// <summary>
    /// AlphaTable a blend that turns some of the screen colour's bits, <see cref="BlendedColor"/> drawn through it; both
    /// put back as they were at the end.
    /// </summary>
    class MCBlendForTest
    {
    public:
        MCBlendForTest() : _Was(AlphaTable), _WasSpecial(SpecialColor)
        {
            MCRenderer::BeforeChange();

            for (size_t i = 0; i < AlphaTable.size(); ++i)
            {
                const size_t turned = i / TableSize % (size_t{1} << TurnedBits);
                AlphaTable[i] = static_cast<uint8_t>(i % TableSize ^ turned);
            }

            SpecialColor[BlendedColor] = 1;
            MCRenderer::AlphaTableChanged();
        }

        ~MCBlendForTest()
        {
            MCRenderer::BeforeChange();
            AlphaTable = _Was;
            SpecialColor = _WasSpecial;
            MCRenderer::AlphaTableChanged();
        }

        MCBlendForTest(const MCBlendForTest&) = delete;
        MCBlendForTest& operator=(const MCBlendForTest&) = delete;

    private:
        decltype(AlphaTable) _Was;
        decltype(SpecialColor) _WasSpecial;
    };

    /// <summary>Data registered as the game's is, while it lives.</summary>
    class MCRegistered
    {
    public:
        MCRegistered(std::vector<uint8_t> bytes, MCDataKind kind) : Bytes(std::move(bytes))
        {
            MCRenderer::RegisterData(Bytes, kind);
        }

        ~MCRegistered() { MCRenderer::UnregisterData(std::span(Bytes).first(1)); }

        MCRegistered(const MCRegistered&) = delete;
        MCRegistered& operator=(const MCRegistered&) = delete;

        std::vector<uint8_t> Bytes;
    };

    /// <summary>A shape table of one frame of random runs, literals and gaps; blended when <paramref name="blended"/>.</summary>
    inline std::vector<uint8_t> SomeShape(int32_t width, int32_t height, bool blended, std::mt19937& dice)
    {
        constexpr int32_t LongestRun = 9;
        std::vector<uint8_t> rows;

        for (int32_t row = 0; row < height; ++row)
        {
            int32_t x = 0;

            // A blended shape's data starts with a literal of one pixel, 0 (03 00).
            if (row == 0 && blended)
            {
                rows.insert(rows.end(), {uint8_t{3}, uint8_t{0}});
                x = 1;
            }

            while (x < width)
            {
                const int32_t count = std::min(width - x, UpTo(dice, LongestRun - 1) + 1);

                switch (dice() % 3)
                {
                    case 0:
                    {
                        rows.insert(rows.end(), {uint8_t{1}, static_cast<uint8_t>(count)});
                        break;
                    }
                    case 1:
                    {
                        const std::vector<uint8_t> pixels = SomeBytes(static_cast<size_t>(count), dice);
                        rows.push_back(static_cast<uint8_t>(count << 1 | 1));
                        rows.insert(rows.end(), pixels.begin(), pixels.end());
                        break;
                    }
                    default:
                    {
                        rows.insert(rows.end(), {static_cast<uint8_t>(count << 1), static_cast<uint8_t>(dice())});
                        break;
                    }
                }

                x += count;
            }

            rows.push_back(0);
        }

        const MCTestShapes::TableFrame frame{0, 0, width, height, rows};
        return MCTestShapes::FramesTable(std::span(&frame, 1));
    }

    /// <summary>A font of one character, 'A', <paramref name="width"/> x <paramref name="height"/> random pixels.</summary>
    inline std::vector<uint8_t> SomeFont(int32_t width, int32_t height, std::mt19937& dice)
    {
        constexpr int32_t Characters = 'A' + 1;
        std::vector<uint8_t> font;
        const auto put = [&font](int32_t value)
        {
            const auto bytes = std::bit_cast<std::array<uint8_t, sizeof(value)>>(value);
            font.insert(font.end(), bytes.begin(), bytes.end());
        };

        put(1);
        put(Characters);
        put(height);
        put(0);

        for (int32_t character = 0; character < Characters; ++character)
        {
            put(static_cast<int32_t>(sizeof(MCVfxFont)) + Characters * static_cast<int32_t>(sizeof(int32_t)));
        }

        put(width);
        const std::vector<uint8_t> pixels = SomeBytes(static_cast<size_t>(width) * static_cast<size_t>(height), dice);
        font.insert(font.end(), pixels.begin(), pixels.end());
        return font;
    }

    /// <summary>A draw on the window: made alike on any of its size.</summary>
    using MCDraw = std::function<void(const std::shared_ptr<MCWindow>&)>;

    /// <summary>What <see cref="SomeDraw"/>'s draws read.</summary>
    struct MCStock
    {
        explicit MCStock(std::mt19937& dice)
            : Shape(SomeShape(70, 41, false, dice), MCDataKind::Shapes)
            , Blended(SomeShape(37, 29, true, dice), MCDataKind::Shapes)
            , Font(SomeFont(11, 13, dice), MCDataKind::Shapes)
            , Picture(MCWindow::Make(80, 60))
        {
            std::ranges::generate(Picture->Bytes(), [&dice] { return static_cast<uint8_t>(dice()); });

            for (size_t table = 0; table < Tables.size(); ++table)
            {
                for (size_t color = 0; color < TableSize; ++color)
                {
                    Tables[table][color] = static_cast<uint8_t>(color ^ (size_t{1} << table));
                }
            }
        }

        MCRegistered Shape;
        MCRegistered Blended;
        MCRegistered Font;
        std::shared_ptr<MCWindow> Picture;
        std::array<std::array<uint8_t, TableSize>, TurnedBits> Tables{};
    };

    /// <summary>A box of the window, some past its edges, on a pane that may cut it.</summary>
    inline MCRect SomeBox(std::mt19937& dice, int32_t width, int32_t height)
    {
        const int32_t x = UpTo(dice, ScreenWidth + 20) - 20;
        const int32_t y = UpTo(dice, ScreenHeight + 20) - 20;
        return MCRect{x, y, x + UpTo(dice, width), y + UpTo(dice, height)};
    }

    /// <summary>Four corners within a box, clockwise (a convex polygon).</summary>
    inline std::array<MCScreenVertex, 4> SomeCorners(std::mt19937& dice)
    {
        constexpr int32_t Shades = 200;
        constexpr int FixedShift = 16;
        const MCRect box = SomeBox(dice, 70, 60);
        const int32_t slant = UpTo(dice, 15);
        const auto shade = [&dice] { return UpTo(dice, Shades) << FixedShift; };
        return {MCScreenVertex{.X = box.X0 + slant, .Y = box.Y0, .C = shade()},
                MCScreenVertex{.X = box.X1 + slant, .Y = box.Y0 + slant, .C = shade()},
                MCScreenVertex{.X = box.X1, .Y = box.Y1 + slant, .C = shade()},
                MCScreenVertex{.X = box.X0, .Y = box.Y1, .C = shade()}};
    }

    /// <summary>One of the game's kinds of draw, anywhere on the window, on a pane of its own or all of it.</summary>
    inline MCDraw SomeDraw(const MCStock& stock, std::mt19937& dice)
    {
        constexpr int32_t Kinds = 22;
        // (A copy that leaves out colour 0x1f; without the high bit it fills with it.)
        constexpr int32_t KeyedCopy = 0x11f;
        const MCRect box = SomeBox(dice, 90, 70);
        const MCRect clip = dice() % 2 == 0 ? MCRect{0, 0, ScreenWidth - 1, ScreenHeight - 1} : SomeBox(dice, 200, 150);
        const auto pane = [clip](const std::shared_ptr<MCWindow>& window)
        { return MCPane{window, clip.X0, clip.Y0, clip.X1, clip.Y1}; };
        const auto color = static_cast<uint8_t>(dice() % 4 == 0 ? MCRenderer::UnderlayKey : UpTo(dice, 255));
        const MCColorTable table = stock.Tables[dice() % stock.Tables.size()];
        const std::optional<MCColorTable> maybeTable =
            dice() % 2 == 0 ? std::optional<MCColorTable>(table) : std::nullopt;
        const std::array<MCScreenVertex, 4> corners = SomeCorners(dice);
        const int32_t radiusX = UpTo(dice, 40) + 1;
        const int32_t radiusY = UpTo(dice, 40) + 1;
        const int32_t one = UpTo(dice, 1);
        const int32_t other = UpTo(dice, 1);

        switch (UpTo(dice, Kinds - 1))
        {
            case 0:
            {
                return [=](const auto& w) { VfxPaneWipe(MCPane{w, box.X0, box.Y0, box.X1, box.Y1}, color); };
            }
            case 1:
            {
                return [=](const auto& w) { VfxTranslateRect(pane(w), box, table); };
            }
            case 2:
            {
                return [=, picture = stock.Picture, key = one != 0 ? KeyedCopy : VfxNoColor](const auto& w)
                { VfxPaneCopy(MCPane::Over(picture), 3, 5, pane(w), box.X0, box.Y0, key); };
            }
            case 3:
            {
                return [=, &stock](const auto& w) { VfxShapeDraw(pane(w), stock.Shape.Bytes, 0, box.X0, box.Y0); };
            }
            case 4:
            {
                return [=, &stock](const auto& w)
                { VfxShapeTranslateDraw(pane(w), stock.Shape.Bytes, 0, box.X0, box.Y0, table); };
            }
            case 5:
            {
                return [=, &stock](const auto& w) { AGShapeDraw(pane(w), stock.Blended.Bytes, 0, box.X0, box.Y0); };
            }
            case 6:
            {
                return [=, &stock](const auto& w)
                { AGShapeTranslateDraw(pane(w), stock.Blended.Bytes, 0, box.X0, box.Y0, table); };
            }
            case 7:
            case 8:
            {
                return [=, &stock](const auto& w)
                { VfxStringDraw(pane(w), box.X0, box.Y0, stock.Font.Bytes, "AAA", maybeTable); };
            }
            case 9:
            {
                // Straight across or down, each way.
                return [=](const auto& w)
                {
                    VfxLineDraw(pane(w), box.X0, box.Y0, one != 0 ? box.X1 : box.X0, one != 0 ? box.Y0 : box.Y1, color);
                    VfxLineDraw(pane(w), box.X1, box.Y1, one != 0 ? box.X0 : box.X1, one != 0 ? box.Y1 : box.Y0, color);
                };
            }
            case 10:
            {
                return [=](const auto& w)
                {
                    VfxLineTranslate(pane(w), box.X0, box.Y0, box.X1, box.Y0, table);
                    VfxLineTranslate(pane(w), box.X1, box.Y1, box.X1, box.Y0, table);
                };
            }
            case 11:
            {
                return [=](const auto& w) { VfxLineDraw(pane(w), box.X0, box.Y1, box.X1, box.Y0, color); };
            }
            case 12:
            {
                return [=](const auto& w)
                {
                    const auto draw = one != 0 ? AGEllipseFill : AGEllipseDraw;
                    draw(pane(w), box.X0, box.Y0, radiusX, radiusY, other != 0 ? BlendedColor : color);
                };
            }
            case 13:
            {
                return [=](const auto& w) { VfxFlatPolygon(pane(w), corners); };
            }
            case 14:
            {
                return [=](const auto& w) { VfxDitheredGouraudPolygon(pane(w), 1 << 15, corners); };
            }
            case 15:
            {
                return [=](const auto& w) { VfxTranslatePolygon(pane(w), corners, table); };
            }
            case 16:
            {
                return [=](const auto& w)
                { AGStatusBar(pane(w), box.X0, box.Y0, box.X0 + 40, box.Y0 + 6, BlendedColor, radiusX); };
            }
            case 17:
            {
                return [=, &stock](const auto& w)
                { CopySprite(pane(w), stock.Picture->Bytes(), box.X0, box.Y0, 80, 60, one, other); };
            }
            case 18:
            {
                return [=, &stock](const auto& w)
                { AGShapeTransform(pane(w), stock.Shape.Bytes, 0, box.X0, box.Y0, one, other); };
            }
            case 19:
            case 20:
            {
                // A unit's that is leaving (MCRenderer::FadingScope), each way a shape is drawn.
                const auto faded = static_cast<uint8_t>(UpTo(dice, 254) + 1);
                const int32_t way = UpTo(dice, 2);
                return [=, &stock](const auto& w)
                {
                    const MCRenderer::FadingScope fading(faded);

                    if (way == 0)
                    {
                        VfxShapeDraw(pane(w), stock.Shape.Bytes, 0, box.X0, box.Y0);
                    }
                    else if (way == 1)
                    {
                        AGShapeTranslateDraw(pane(w), stock.Blended.Bytes, 0, box.X0, box.Y0, table);
                    }
                    else
                    {
                        AGShapeTransform(pane(w), stock.Shape.Bytes, 0, box.X0, box.Y0, one, other);
                    }
                };
            }
            default:
            {
                return [=, &stock](const auto& w)
                {
                    VfxPixelWrite(pane(w), box.X0, box.Y0, color);
                    VfxLineToPane(pane(w), box.Y1, stock.Picture->Bytes().first(static_cast<size_t>(radiusX) * 4));
                };
            }
        }
    }
}
