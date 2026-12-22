#include "stdafx.h"
#include "sprite/MCPaletteNight.h"
#include "color/MCPalette.h"
#include "platform/MCRenderer.h"
#include "vfx/MCVfxFunctions.h"

namespace
{
    /// <summary>
    /// A beam's box is taken this many degrees wider than its spread to each side (a lamp's beam, tipped down, lights
    /// a little wider near the lamp), and this many pixels wider all round (the arc's samples cut its curve short).
    /// </summary>
    constexpr float BoxMoreDegrees = 5.0f;
    constexpr float BoxMorePixels = 2.0f;
    /// <summary>The points a beam's box is taken round along the far end of its reach.</summary>
    constexpr int32_t BoxArcPoints = 5;
    /// <summary>
    /// The beams' lift is worked out once a cell this many pixels square, at its middle: its levels' steps are too
    /// faint for the cells' stairs to show, and it's a quarter of the work.
    /// </summary>
    constexpr int32_t LiftCell = MCWindowShade::CellSize;
    constexpr float CellMiddle = static_cast<float>(LiftCell) * 0.5f;
    /// <summary>
    /// A beam in the air, from the lamp to where its middle meets the ground, lifts at most this share of the night
    /// (the ground it lights, all of it). The rest is the shape of HD lighting's (composite.pshader's AirBeamsAt, whose
    /// constants these are): it fades out this far past where its middle meets the ground (a share of the way from
    /// its lamp), widens from this many pixels at its lamp, is full within this share of its width, and fades out as
    /// its unit faces away (its share up the screen from AirBeamHideFrom to AirBeamHidden), behind its unit.
    /// </summary>
    constexpr float AirLift = 0.75f;
    constexpr float AirBeamLength = 1.1f;
    constexpr float AirBeamLampWidth = 1.0f;
    constexpr float AirBeamFull = 0.4f;
    constexpr float AirBeamHideFrom = 0.2f;
    constexpr float AirBeamHidden = 0.7f;

    /// <summary>The beams the frame's units shine, drawn at the frame's end.</summary>
    std::vector<MCSceneLight>& Beams()
    {
        static std::vector<MCSceneLight> beams;
        return beams;
    }

    /// <summary>A beam and the box of the world (inclusive) that its light can reach.</summary>
    struct BeamBox
    {
        MCRect Box;
        std::reference_wrapper<const MCSceneLight> Beam;
        /// <summary>Its way along the ground (a unit vector, a screen height the aspect of one).</summary>
        float WayX = 0.0f;
        float WayY = 0.0f;
        /// <summary>
        /// Its beam in the air on the screen: from its lamp, its way to where its middle meets the ground (and one over
        /// that way's length squared, and its length), its spread (its half width a pixel along), and how much it
        /// shows as its unit faces away.
        /// </summary>
        float LampX = 0.0f;
        float LampY = 0.0f;
        float AirX = 0.0f;
        float AirY = 0.0f;
        float AirPerLength2 = 0.0f;
        float AirLength = 0.0f;
        float AirSpread = 0.0f;
        float AirShows = 0.0f;
    };

    /// <summary>HLSL's smoothstep: 0 at or below <paramref name="low"/>, 1 at or above <paramref name="high"/>.</summary>
    float SmoothStep(float low, float high, float x)
    {
        const float t = std::clamp((x - low) / (high - low), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    /// <summary>
    /// <paramref name="beam"/>'s box in a world <paramref name="width"/> by <paramref name="height"/> pixels: the
    /// ground ahead of its lamp within its reach and a little more than its spread (along the ground a screen height
    /// <paramref name="aspect"/> of one); none for a beam pointing nowhere or wholly off the world.
    /// </summary>
    std::optional<BeamBox> BoxOf(const MCSceneLight& beam, int32_t width, int32_t height, float aspect)
    {
        const float aimX = beam.SpotX;
        const float aimY = beam.SpotY / aspect;
        const float aim = std::hypot(aimX, aimY);

        if (aim <= 0.0f || beam.Reach <= 0.0f)
        {
            return std::nullopt;
        }

        const float wayX = aimX / aim;
        const float wayY = aimY / aim;
        const float spread = (MCSceneLights::HeadlightDegrees + BoxMoreDegrees) * std::numbers::pi_v<float> / 180.0f;
        // Its lamp (its beam in the air starts there), and the far end of its reach.
        float left = beam.X0;
        float right = beam.X0;
        float top = beam.Y0 - beam.Height;
        float bottom = beam.Y0;

        for (int32_t point = 0; point < BoxArcPoints; point++)
        {
            const float turn = spread * (2.0f * static_cast<float>(point) / (BoxArcPoints - 1) - 1.0f);
            const float x = beam.X0 + beam.Reach * (wayX * std::cos(turn) - wayY * std::sin(turn));
            const float y = beam.Y0 + beam.Reach * (wayX * std::sin(turn) + wayY * std::cos(turn)) * aspect;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }

        const MCRect box{std::max(0, static_cast<int32_t>(std::floor(left - BoxMorePixels))),
                         std::max(0, static_cast<int32_t>(std::floor(top - BoxMorePixels))),
                         std::min(width - 1, static_cast<int32_t>(std::ceil(right + BoxMorePixels))),
                         std::min(height - 1, static_cast<int32_t>(std::ceil(bottom + BoxMorePixels)))};

        if (box.X1 < box.X0 || box.Y1 < box.Y0)
        {
            return std::nullopt;
        }

        BeamBox found{box, beam, wayX, wayY};
        found.LampX = beam.X0;
        found.LampY = beam.Y0 - beam.Height;
        found.AirX = beam.SpotX;
        found.AirY = beam.SpotY + beam.Height;
        const float airLength2 = found.AirX * found.AirX + found.AirY * found.AirY;

        if (airLength2 > 0.0f && beam.SpotCos > 0.0f)
        {
            found.AirLength = std::sqrt(airLength2);
            found.AirPerLength2 = 1.0f / airLength2;
            found.AirSpread = std::sqrt(std::max(1.0f - beam.SpotCos * beam.SpotCos, 0.0f)) / beam.SpotCos;
            found.AirShows = 1.0f - SmoothStep(AirBeamHideFrom, AirBeamHidden, -found.AirY / found.AirLength);
        }

        return found;
    }

    /// <summary>
    /// How much of its light <paramref name="box"/>'s beam in the air shows at window point (<paramref name="x"/>,
    /// <paramref name="y"/>), 0 to 1: as HD lighting's beam in the air (composite.pshader's AirBeamsAt), without the
    /// units in its way.
    /// </summary>
    float AirAt(const BeamBox& box, float x, float y)
    {
        if (box.AirShows <= 0.0f)
        {
            return 0.0f;
        }

        const float dx = x - box.LampX;
        const float dy = y - box.LampY;
        const float t = (dx * box.AirX + dy * box.AirY) * box.AirPerLength2;

        if (t <= 0.0f || t >= AirBeamLength)
        {
            return 0.0f;
        }

        // Its half width there: the beam's spread over the way from the lamp.
        const float width = AirBeamLampWidth + t * box.AirLength * box.AirSpread;
        const float offX = dx - box.AirX * t;
        const float offY = dy - box.AirY * t;
        const float off2 = offX * offX + offY * offY;

        if (off2 >= width * width)
        {
            return 0.0f;
        }

        const float across = std::sqrt(off2) / width;
        return (1.0f - t / AirBeamLength) * box.AirShows * (1.0f - SmoothStep(AirBeamFull, 1.0f, across));
    }

    /// <summary>
    /// How much of the night <paramref name="box"/>'s beam lifts at window point (<paramref name="atX"/>,
    /// <paramref name="atY"/>), 0 to 1 (along the ground a screen height <paramref name="aspect"/> of one): the
    /// ground's by its light (none at once outside its reach and spread, which <paramref name="spreadTan2"/>, the box's
    /// spread's tangent squared, bounds), or its beam in the air's.
    /// </summary>
    float LiftAt(const BeamBox& box, float atX, float atY, float aspect, float spreadTan2)
    {
        const MCSceneLight& beam = box.Beam;
        const float air = AirLift * AirAt(box, atX, atY);
        const float dx = atX - beam.X0;
        const float dy = (atY - beam.Y0) / aspect;
        const float along = dx * box.WayX + dy * box.WayY;
        const float across = dx * box.WayY - dy * box.WayX;

        if (along <= 0.0f || dx * dx + dy * dy >= beam.Reach * beam.Reach ||
            across * across > along * along * spreadTan2)
        {
            return air;
        }

        return std::max(air, MCSceneLights::GroundLight(beam, atX, atY, aspect) / MCSceneLights::HeadlightLight());
    }

    /// <summary>
    /// Whether the night over the world in <paramref name="pane"/> is laid over the picture made of it (its window's shade):
    /// the CPU draws the world, and the pane is all of its window.
    /// </summary>
    bool LaidOver(const MCPane& pane)
    {
        // PROBE (never merged): MC_PROBE_OLD darkens the world's own pixels, as before.
        static const bool old = SDL_getenv("MC_PROBE_OLD") != nullptr;

        if (old)
        {
            return false;
        }

        const std::shared_ptr<const MCWindow> window = pane.Window.lock();
        return MCRenderer::GpuDrawing() == MCGpuDrawing::Off && window != nullptr && window->Pixels != nullptr &&
               !window->View.has_value() && pane.X0 == 0 && pane.Y0 == 0 && pane.X1 == window->XMax &&
               pane.Y1 == window->YMax;
    }

    /// <summary>The night's tables, by their numbers: the art as drawn, then the palette's darkening ones.</summary>
    std::vector<uint8_t> NightTables(const MCPalette& palette)
    {
        std::vector<uint8_t> tables(static_cast<size_t>(MCPaletteNight::NightDim + 1) * MCWindowShade::TableSize);

        for (int32_t dim = 0; dim <= MCPaletteNight::NightDim; dim++)
        {
            const auto table =
                tables.begin() + static_cast<ptrdiff_t>(dim) * static_cast<ptrdiff_t>(MCWindowShade::TableSize);

            // The palette's second haze set darkens (the first lightens, as haze).
            if (const std::optional<MCColorTable> darker = palette.GetHazePalette(-dim); darker.has_value())
            {
                std::ranges::copy(*darker, table);
            }
            else
            {
                std::iota(table, table + static_cast<ptrdiff_t>(MCWindowShade::TableSize), uint8_t{0});
            }
        }

        return tables;
    }
}

namespace MCPaletteNight
{
    bool Shown()
    {
        return MCSceneLights::PlayedTime() == MCTimeOfDay::Night && !MCSceneLights::LightingDrawn();
    }

    std::optional<MCTableFit> NightFit()
    {
        const MCPalette& palette = GamePalette();
        const std::optional<MCColorTable> table =
            Shown() && palette.NumBitmapHazeLevels > 0 ? palette.GetHazePalette(-NightDim) : std::nullopt;

        if (!table.has_value())
        {
            return std::nullopt;
        }

        // The palette's colours are 6 bits a channel.
        constexpr int32_t SixToEightBits = 2;
        const std::span<const MCVfxRgb, MCPalette::ColorCount> colours = palette.Colors();
        return FitColorTable(
            [colours](int32_t index)
            {
                const MCVfxRgb& colour = colours[static_cast<size_t>(index)];
                return std::array<uint8_t, 3>{static_cast<uint8_t>(colour.R << SixToEightBits),
                                              static_cast<uint8_t>(colour.G << SixToEightBits),
                                              static_cast<uint8_t>(colour.B << SixToEightBits)};
            },
            *table);
    }

    int32_t DimFor(float lift)
    {
        return static_cast<int32_t>(std::lround(static_cast<float>(NightDim) * (1.0f - std::clamp(lift, 0.0f, 1.0f))));
    }

    MCWindowShade NightOf(int32_t width, int32_t height, std::span<const MCSceneLight> beams, float aspect)
    {
        MCWindowShade night = MCWindowShade::Even(width, height, static_cast<uint8_t>(NightDim));
        std::vector<BeamBox> boxes;

        // (A ground seen edge on has no beams on it.)
        for (const MCSceneLight& beam : aspect > 0.0f ? beams : std::span<const MCSceneLight>())
        {
            if (const std::optional<BeamBox> box = BoxOf(beam, width, height, aspect); box.has_value())
            {
                boxes.push_back(*box);
            }
        }

        const float spread = (MCSceneLights::HeadlightDegrees + BoxMoreDegrees) * std::numbers::pi_v<float> / 180.0f;
        const float spreadTan2 = std::tan(spread) * std::tan(spread);

        for (size_t at = 0; at < night.Rows.size(); at++)
        {
            const auto cellRow = static_cast<int32_t>(at);
            const auto columnsOf = [](const BeamBox& box)
            { return std::pair(box.Box.X0 / LiftCell, box.Box.X1 / LiftCell); };
            const auto crosses = [cellRow](const BeamBox& box)
            { return box.Box.Y0 / LiftCell <= cellRow && box.Box.Y1 / LiftCell >= cellRow; };
            // The cells the beams may reach on the row (the rest is the night).
            int32_t first = width;
            int32_t last = -1;

            for (const BeamBox& box : boxes | std::views::filter(crosses))
            {
                const auto [left, right] = columnsOf(box);
                first = std::min(first, left);
                last = std::max(last, right);
            }

            if (last < first)
            {
                continue;
            }

            MCWindowShade::MCRow& row = night.Rows[at];
            row = MCWindowShade::MCRow{.First = first, .Count = last - first + 1, .At = night.Own.size()};
            night.Own.resize(night.Own.size() + static_cast<size_t>(row.Count), night.Rest);
            const std::span<uint8_t> own = std::span(night.Own).subspan(row.At);
            const float atY = static_cast<float>(cellRow * LiftCell) + CellMiddle;

            // Each cell's lift, at its middle.
            for (const BeamBox& box : boxes | std::views::filter(crosses))
            {
                const auto [left, right] = columnsOf(box);

                for (int32_t column = left; column <= right; column++)
                {
                    const float atX = static_cast<float>(column * LiftCell) + CellMiddle;

                    if (const float lift = LiftAt(box, atX, atY, aspect, spreadTan2); lift > 0.0f)
                    {
                        uint8_t& dim = own[static_cast<size_t>(column - first)];
                        dim = std::min(dim, static_cast<uint8_t>(DimFor(lift)));
                    }
                }
            }
        }

        return night;
    }

    std::vector<MCShade> Shades(int32_t width, int32_t height, std::span<const MCSceneLight> beams, float aspect)
    {
        const MCWindowShade night = NightOf(width, height, beams, aspect);
        std::vector<MCShade> shades;

        if (width <= 0)
        {
            return shades;
        }

        // The shades the row of cells above ended (each row's runs carry on down while they keep their place and table).
        std::vector<size_t> open;
        std::vector<size_t> next;

        for (size_t at = 0; at < night.Rows.size(); at++)
        {
            const MCWindowShade::MCRow& row = night.Rows[at];
            const int32_t top = static_cast<int32_t>(at) * LiftCell;
            const int32_t bottom = std::min(top + LiftCell, height) - 1;
            // The row above's shades, in their order across, and the next that may carry on into this row.
            size_t above = 0;
            const auto addRun = [&](int32_t x0, int32_t x1, uint8_t dim)
            {
                while (above < open.size() && shades[open[above]].Rect.X0 < x0)
                {
                    above++;
                }

                if (above < open.size() && shades[open[above]].Rect.X0 == x0 && shades[open[above]].Rect.X1 == x1 &&
                    shades[open[above]].Dim == dim)
                {
                    shades[open[above]].Rect.Y1 = bottom;
                    next.push_back(open[above]);
                }
                else
                {
                    shades.push_back(MCShade{MCRect{x0, top, x1, bottom}, dim});
                    next.push_back(shades.size() - 1);
                }
            };

            // The row's runs: outside its own cells it holds the night throughout.
            int32_t x0 = 0;
            uint8_t run = night.TableOf(row, 0);

            for (int32_t column = std::max(row.First, 1); column <= row.End() && column * LiftCell < width; column++)
            {
                if (const uint8_t dim = night.TableOf(row, column); dim != run)
                {
                    addRun(x0, column * LiftCell - 1, run);
                    x0 = column * LiftCell;
                    run = dim;
                }
            }

            addRun(x0, width - 1, run);
            open.swap(next);
            next.clear();
        }

        return shades;
    }

    bool Darkens(const MCPane& pane)
    {
        return Shown() && !LaidOver(pane);
    }

    void Begin()
    {
        Beams().clear();
    }

    void AddBeam(const MCSceneLight& beam)
    {
        Beams().push_back(beam);
    }

    void Draw(const MCPane& pane)
    {
        const std::vector<MCSceneLight> beams = std::exchange(Beams(), {});
        const MCPalette& palette = GamePalette();
        const std::shared_ptr<MCWindow> window = pane.Window.lock();
        // A palette without darkening tables (none of the game's) has nothing to dim with.
        const bool dims = Shown() && palette.NumBitmapHazeLevels > 0;
        const int32_t width = pane.X1 - pane.X0 + 1;
        const int32_t height = pane.Y1 - pane.Y0 + 1;

        if (dims && LaidOver(pane))
        {
            MCWindowShade night = NightOf(width, height, beams, MCSceneLights::GroundAspect());
            night.Tables = NightTables(palette);

            // The last frame's stays while it's the same, so what follows it sees no change.
            if (window->Shade == nullptr || !night.Same(*window->Shade))
            {
                window->Shade = std::make_shared<const MCWindowShade>(std::move(night));
            }

            return;
        }

        if (window != nullptr)
        {
            window->Shade = nullptr;
        }

        if (!dims)
        {
            return;
        }

        const std::vector<MCShade> shades = Shades(width, height, beams, MCSceneLights::GroundAspect());

        for (const MCShade& shade : shades)
        {
            if (shade.Dim == 0)
            {
                continue;
            }

            // The palette's second haze set darkens (the first lightens, as haze).
            const std::optional<MCColorTable> table = palette.GetHazePalette(-shade.Dim);

            if (table.has_value() && VfxTranslateRect(pane, shade.Rect, *table) != 0)
            {
                return;
            }
        }
    }
} // namespace MCPaletteNight
