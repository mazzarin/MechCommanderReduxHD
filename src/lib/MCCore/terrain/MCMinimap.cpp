#include "stdafx.h"
#include "terrain/MCMinimap.h"
#include "camera/MCCamera.h"
#include "engine/MCFont.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiPort.h"
#include "iface/MCBattleModel.h"
#include "iface/MCTacticalInterface.h"
#include "lib/MCFatal.h"
#include "main/MCGamePaths.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCCoopMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "object/MCArtillery.h"
#include "object/MCArtilleryType.h"
#include "object/MCBigGameObject.h"
#include "object/MCContactSystem.h"
#include "object/MCForces.h"
#include "object/MCMechWarrior.h"
#include "object/MCMover.h"
#include "object/MCObjectQueue.h"
#include "object/MCObjectSystem.h"
#include "platform/MCDisplay.h"
#include "platform/MCInput.h"
#include "sprite/MCHdArt.h"
#include "terrain/MCMapBlockManager.h"
#include "terrain/MCTacticalMap.h"
#include "terrain/MCTerrain.h"
#include "vfx/MCVfxFunctions.h"

using namespace MCTacmapLayout;

bool MCMinimap::MarkersLit = false;
float MCMinimap::MarkerBlinkTime = 0.0f;

namespace
{
    /// <summary>The objectives' markers' blink: a toggle every fifth of a second (a double, as 1998 compared).</summary>
    constexpr double MarkerBlinkSeconds = 0.2;

    /// <summary>
    /// Whether a scroll position keeps the zoomed view's both edges on the map picture (<paramref name="side"/>
    /// pixels along that axis).
    /// </summary>
    bool ScrollInPicture(int32_t scroll, int32_t side, int32_t zoom)
    {
        const int32_t half = side >> 1;
        const int32_t zoomedHalf = half / zoom;
        const int32_t low = (scroll - zoomedHalf) + half;
        const int32_t high = (zoomedHalf - half) + side + scroll;
        return low >= 0 && low <= side - 1 && high >= 0 && high <= side - 1;
    }

    /// <summary>The MFD pixel of <paramref name="world"/> on the map pane (the map's position, less the pane's corner).</summary>
    std::pair<int32_t, int32_t> MapPixel(MCMinimap& map, const MCVector3D& world)
    {
        MCVector3D pos(world.X, world.Y, 0.0f);
        map.WorldToTacMap(pos, true);
        return {static_cast<int32_t>(std::floor(static_cast<double>(pos.X))) - map.MapPane.X0,
                static_cast<int32_t>(std::floor(static_cast<double>(pos.Y))) - map.MapPane.Y0};
    }

    /// <summary>The objectives' dots' colour (white).</summary>
    constexpr uint8_t ObjectiveDotColor = 0x1f;
    /// <summary>The objectives' numbers' colour: a pending objective's (yellow).</summary>
    constexpr uint8_t ObjectiveNumberColor = 0xf2;
    /// <summary>Port-only: the objectives' numbers' strokes on a sharp screen, in window pixels (the original's 1).</summary>
    constexpr float ObjectiveNumberWidth = 1.5f;
    /// <summary>Port-only: their dark outline, a window pixel past the strokes to each side.</summary>
    constexpr float ObjectiveOutlineWidth = ObjectiveNumberWidth + 2.0f;
    /// <summary>Port-only: the outline's colour, the grey ramp's black.</summary>
    constexpr uint8_t ObjectiveOutlineColor = 0x10;
    /// <summary>Port-only: how much further right an outlined number sits, so its outline clears the dot.</summary>
    constexpr int32_t ObjectiveOutlineShift = 2;

    /// <summary>
    /// Port-only: whether the objectives' numbers are drawn bolder with a dark outline: on a sharp screen (HD art on the
    /// GPU), where lines are drawn smooth. The units' dots are still drawn over them, as the original's.
    /// </summary>
    bool OutlineObjectiveNumbers()
    {
        const std::shared_ptr<MCDisplay> display = MCInput::Display();
        return display != nullptr && display->SharpScreen();
    }

    /// <summary>
    /// The home side's pending objectives that have a position, while the markers are lit: a numbered dot. With
    /// <paramref name="outlined"/> (port-only), each number is drawn bolder over a dark outline.
    /// </summary>
    void DrawObjectiveMarkers(MCMinimap& map, bool outlined)
    {
        const auto numObjectives = static_cast<int32_t>(HomeTeam()->NumObjectives);
        MCFont& font = *LineFont();
        const float strokeWidth = font.StrokeWidth;
        // The numbers are at the font's double scale (OB-182: the original took whatever scale the font's last user
        // left, the hover tag's 1.0 among them).
        font.Scale = 2.0f;
        font.Scaled = true;

        for (int32_t i = 0; i < numObjectives; i++)
        {
            const MCScenarioObjective& objective = Scenario()->Objectives[HomeTeam()->FirstObjective + i];

            if (objective.Position[0] == -99.0f || objective.Position[1] == -99.0f || objective.Position[2] == -99.0f ||
                objective.Status != 0 || !MCMinimap::MarkersLit)
            {
                continue;
            }

            const auto [xPos, yPos] = MapPixel(map, MCVector3D(objective.Position[0], objective.Position[1], 0.0f));
            AGEllipseFill(map.MapPane, xPos, yPos, 2, 2, ObjectiveDotColor);
            const std::string number = std::format("{}", i + 1);
            int32_t numberX = xPos;

            if (outlined)
            {
                numberX += ObjectiveOutlineShift;
                font.StrokeWidth = ObjectiveOutlineWidth;
                font.Print(numberX, yPos, number, ObjectiveOutlineColor, map.MapPane);
                font.StrokeWidth = ObjectiveNumberWidth;
            }

            // The pending objective's colour (the status is 0 here).
            font.Print(numberX, yPos, number, ObjectiveNumberColor, map.MapPane);
            font.StrokeWidth = strokeWidth;
        }
    }

    /// <summary>The dot at a co-op mark's spot, in the minimap's pixels (a unit's size).</summary>
    constexpr int32_t MarkDot = 2;

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Pause, ending early and marks"): the co-op players' marks
    /// that still show, each in its player's colour: a ring closing in on its spot, and a dot there.
    /// </summary>
    void DrawMarks(MCMinimap& map)
    {
        if (!BattleOpen())
        {
            return;
        }

        const auto now = std::chrono::steady_clock::now();

        for (const MCMapMark& mark : TacticalInterface()->Battle().MarksAt(now))
        {
            const auto [xPos, yPos] = MapPixel(map, MCVector3D(mark.X, mark.Y, 0.0f));
            const uint8_t color = MCCoopMission::MarkColor(mark.PlayerNumber);
            const int32_t ring = MCCoopMission::MarkRing(now - mark.Made);
            AGEllipseDraw(map.MapPane, xPos, yPos, ring, ring, color);
            AGEllipseFill(map.MapPane, xPos, yPos, MarkDot, MarkDot, color);
        }
    }

    /// <summary>
    /// Port-only (Redux HD): whether <paramref name="obj"/> is a match map's third side's: one of its units (its
    /// commander's, MCForces::RenegadesCommander), whichever team it fights alongside, or what is on its side as both
    /// teams' enemy (MCRenegadesAlignment). Never outside a match.
    /// </summary>
    bool OnThirdSide(MCGameObject& obj)
    {
        if (MultiPlayer() == nullptr)
        {
            return false;
        }

        return obj.GetAlignment() == MCRenegadesAlignment ||
               (IsMoverClass(obj.ObjectClass) && obj.GetCommanderId() == MCForces::RenegadesCommander &&
                MCMatchHas(MCMatchFeature::Renegades));
    }

    /// <summary>
    /// Port-only (Redux HD): the colour <paramref name="obj"/> takes on the map if it is a match map's third side's
    /// (OnThirdSide): MCTacticalMap::ThirdSideAllyColor on the home side's alignment,
    /// MCTacticalMap::ThirdSideEnemyColor against it. Nothing for anyone else's, which keep their 1998 colours.
    /// </summary>
    std::optional<uint8_t> ThirdSideColor(MCGameObject& obj, int32_t homeAlignment)
    {
        if (!OnThirdSide(obj))
        {
            return std::nullopt;
        }

        return obj.GetAlignment() == homeAlignment ? MCTacticalMap::ThirdSideAllyColor
                                                   : MCTacticalMap::ThirdSideEnemyColor;
    }

    /// <summary>
    /// Draws a contact's sensor range around its dot: red, or white for the home side's alignment, or yellow while
    /// the sensor is weakened. Port-only (Redux HD): a match map's third side's in its colour (ThirdSideColor) once
    /// <paramref name="identified"/>, as its dot is: an unidentified contact's ring doesn't say whose it is.
    /// </summary>
    void DrawSensorRange(MCMinimap& map, MCGameObject& obj, int32_t xPos, int32_t yPos, int32_t homeAlignment,
                         bool identified)
    {
        std::shared_ptr<MCSensorSystem> sensor = static_cast<MCMover&>(obj).SensorSystem.lock();
        float range = -1.0f;

        if (sensor != nullptr && sensor->Enabled() != 0)
        {
            range = (sensor->GetSkilledRange() * WorldUnitsPerMeter) / map.MetersPerPixel;
        }

        if (range <= 0.0)
        {
            return;
        }

        uint8_t color = 0xef;

        if (obj.GetAlignment() == homeAlignment)
        {
            color = 0x1f;
        }

        if (const std::optional<uint8_t> third = ThirdSideColor(obj, homeAlignment); identified && third.has_value())
        {
            color = *third;
        }

        if (sensor->Multiplier < 1.0)
        {
            color = 0xf2;
        }

        const auto radius = static_cast<int32_t>(range);
        AGEllipseDraw(map.MapPane, xPos, yPos, radius, radius, color);
    }

}

/// <summary>
/// Port-only (Redux HD; the software renderer): the minimap's map picture and fog as last drawn on their square
/// (MCMinimap::LayKeptSquare), on pictures of the square's part of the frame, filled with 0xff before: the colour both
/// leave out (VfxMapTransparent), so a pixel still 0xff is one they leave as it was. Laid on the frame with 0xff left
/// out, they make the pixels drawing them makes, whatever lay there.
/// </summary>
struct MCKeptSquare
{
    /// <summary>What the pictures were drawn from (bar the fog's pixels, kept below).</summary>
    struct MCFrom
    {
        /// <summary>
        /// The frame's window's size (the pictures'), the part of it the picture can reach, inclusive, and the frame's
        /// pane on it.
        /// </summary>
        int32_t WindowWidth = 0;
        int32_t WindowHeight = 0;
        int32_t RegionX0 = 0;
        int32_t RegionY0 = 0;
        int32_t RegionX1 = -1;
        int32_t RegionY1 = -1;
        int32_t PaneX0 = 0;
        int32_t PaneY0 = 0;
        int32_t PaneX1 = 0;
        int32_t PaneY1 = 0;
        /// <summary>The map's projection and look.</summary>
        int32_t Left = 0;
        int32_t Top = 0;
        int32_t Side = 0;
        int32_t Zoom = 0;
        int32_t ScrollX = 0;
        int32_t ScrollY = 0;
        int32_t MapWidth = 0;
        int32_t MapHeight = 0;
        float MetersPerPixel = 0.0f;
        int32_t Revealed = 0;
        float MapLeft = 0.0f;
        float MapTop = 0.0f;
        float PerVertex = 0.0f;
        /// <summary>The map picture (never drawn on once read) and the fog's picture: compared, never read through.</summary>
        const MCWindow* Picture = nullptr;
        const uint8_t* PicturePixels = nullptr;
        const uint8_t* Fog = nullptr;
        size_t FogBytes = 0;

        bool operator==(const MCFrom&) const = default;
    };

    /// <summary>Whether <see cref="Picture"/> holds the map picture drawn from <see cref="From"/>.</summary>
    bool Valid = false;
    MCFrom From;
    /// <summary>The map picture drawn, and the fog drawn over it.</summary>
    std::shared_ptr<MCWindow> Picture;
    std::shared_ptr<MCWindow> Drawn;
    /// <summary>The fog's pixels <see cref="Drawn"/> was drawn with.</summary>
    std::vector<uint8_t> Fog;
};

MCMinimap::MCMinimap() : _Kept(std::make_unique<MCKeptSquare>())
{
}

MCMinimap::~MCMinimap() = default;

auto MCMinimap::Load() -> void
{
    Zoom = 1;
    ZoomOffset = 0;
    ScrollX = 0;
    ScrollY = 0;
    MapVertexSide = MCTerrain::VerticesBlockSide * MCTerrain::BlocksMapSide;

    // The map picture.
    MapPort = std::make_unique<MCGuiPort>();
    std::string pictureName = GamePath(TerrainPath, Terrain()->Name, ".tga");
    const int32_t result = MapPort->Init(pictureName.data());
    Assert(result == 0, static_cast<uint32_t>(result), " could not start tacticalMap ");
    MapWidth = MapPort->Bitmap().XMax;
    MapHeight = MapPort->Bitmap().YMax;

    // Port-only: the map's own HD minimap, where the pack has none (MCHdArt::NoteMapPicture).
    if (const std::shared_ptr<MCTexture> picture = MapPort->Bitmap().Texture.lock(); picture != nullptr)
    {
        MCHdArt::NoteMapPicture(pictureName, picture->Pixels, picture->Width, picture->Height);
    }

    MapDiagonal = MapDiagonalMeters(MapVertexSide, MCTerrain::MetersPerVertex);
    SetMetersPerPixel();
}

auto MCMinimap::SetSquare(MCMinimapSquare square) -> void
{
    Square = square;
    SetMetersPerPixel();
}

auto MCMinimap::SetMetersPerPixel() -> void
{
    // At 1x the map's diagonal spans the square's side twice over (1998's 1/260 for its 130 pixels).
    const float diagonalToPixels = 1.0f / static_cast<float>(2 * Square.Side);
    MetersPerPixel = (MapDiagonal * diagonalToPixels) / static_cast<float>(Zoom);
}

auto MCMinimap::Recentre() -> void
{
    SetMetersPerPixel();

    if (Eye() == nullptr)
    {
        return;
    }

    MCVector3D center = Eye()->Position;
    ScrollY = 0;
    ScrollX = 0;
    const auto zoom = static_cast<float>(Zoom);
    // The picture's pixels per square pixel at 1x (1998's 1/130).
    const float pictureToPixels = 1.0f / static_cast<float>(Square.Side);
    const float scaleX = (static_cast<float>(MapWidth) * pictureToPixels) / zoom;
    const float scaleY = (static_cast<float>(MapHeight) * pictureToPixels) / zoom;

    if (Zoom == 1)
    {
        return;
    }

    WorldToTacMap(center, true);
    const float half = static_cast<float>(Square.Side) * 0.5f;
    center.X = (center.X - (static_cast<float>(Square.Left) + half)) * scaleX;
    center.Y = (center.Y - (static_cast<float>(Square.Top) + half)) * scaleY;
    SetScrollMapPosition(static_cast<int32_t>(center.X), static_cast<int32_t>(center.Y));
}

auto MCMinimap::ZoomIn() -> bool
{
    Zoom *= 2;
    bool zoomed = false;

    if (Zoom <= MostZoom)
    {
        ZoomOffset += (MapVertexSide >> 1) / Zoom;
        zoomed = true;
    }
    else
    {
        Zoom = MostZoom;
    }

    Recentre();
    return zoomed;
}

auto MCMinimap::ZoomOut() -> bool
{
    ZoomOffset = std::max(ZoomOffset - (MapVertexSide >> 1) / Zoom, 0);
    Zoom >>= 1;
    bool zoomed = true;

    if (Zoom == 0)
    {
        Zoom = 1;
        zoomed = false;
    }

    Recentre();
    return zoomed;
}

auto MCTacmapProjection::WorldToMap(MCVector3D& pos, bool scrolled) const -> void
{
    // Rotate 45 degrees (the map is drawn diamond-wise), then scale to pixels about the map's centre.
    const auto side = static_cast<float>(Square.Side);
    const float half = side * 0.5f;
    const float centerX = static_cast<float>(Square.Left) + half;
    const float top = static_cast<float>(Square.Top);
    const float worldX = pos.X;
    const float worldY = pos.Y;
    pos.X = worldX * MapRotation + worldY * MapRotation;
    const float rotatedY = worldY * MapRotation - worldX * MapRotation;
    pos.Y = rotatedY;

    if (scrolled)
    {
        pos.X = pos.X / MetersPerPixel;
        pos.Y = rotatedY / MetersPerPixel;
        pos.Z = pos.Z / MetersPerPixel;
        const auto zoom = static_cast<float>(Zoom);
        pos.X = (pos.X + centerX) - (side / static_cast<float>(MapWidth)) * zoom * static_cast<float>(ScrollX);
        pos.Y = ((half - pos.Y) + top) - (side / static_cast<float>(MapHeight)) * zoom * static_cast<float>(ScrollY);
        return;
    }

    const float scale = static_cast<float>(Zoom) * MetersPerPixel;
    const float pixelX = pos.X / scale;
    const float pixelY = rotatedY / scale;
    pos.Z = pos.Z / scale;
    pos.X = pixelX + half;
    pos.Y = half - pixelY;
}

auto MCTacmapProjection::MapToWorld(MCVector3D& pos, bool scrolled) const -> void
{
    const auto side = static_cast<float>(Square.Side);
    const float half = side * 0.5f;
    const auto left = static_cast<float>(Square.Left);
    const auto top = static_cast<float>(Square.Top);
    pos.Z = 0.0f;

    if (scrolled)
    {
        const auto zoom = static_cast<float>(Zoom);
        pos.X = ((side / static_cast<float>(MapWidth)) * zoom * static_cast<float>(ScrollX) + pos.X) - left;
        pos.Y = ((side / static_cast<float>(MapHeight)) * zoom * static_cast<float>(ScrollY) + pos.Y) - top;
    }

    const float pixelX = pos.X - half;
    const float pixelY = half - pos.Y;

    if (scrolled)
    {
        pos.X = pixelX * MetersPerPixel;
        pos.Y = pixelY * MetersPerPixel;
    }
    else
    {
        const float scale = static_cast<float>(Zoom) * MetersPerPixel;
        pos.X = pixelX * scale;
        pos.Y = pixelY * scale;
    }

    // Rotate back.
    const float rotatedX = pos.X;
    const float rotatedY = pos.Y;
    pos.X = rotatedX * MapRotation + rotatedY * -MapRotation;
    pos.Y = rotatedY * MapRotation - rotatedX * -MapRotation;
}

auto MCMinimap::WorldToTacMap(MCVector3D& pos, bool scrolled) const -> void
{
    Projection().WorldToMap(pos, scrolled);
}

auto MCMinimap::PlaceOf(MCVector3D pos) const -> MCMapPlace
{
    WorldToTacMap(pos, false);
    const auto side = static_cast<float>(Square.Side);
    return {.X = std::clamp(pos.X / side, 0.0f, 1.0f), .Y = std::clamp(pos.Y / side, 0.0f, 1.0f)};
}

auto MCMinimap::TacMapToWorld(MCVector3D& pos, bool scrolled) const -> void
{
    // Back to the world, and stand the point on the ground.
    Projection().MapToWorld(pos, scrolled);
    pos.Z = TerrainElevationAt(pos);
}

auto MCMinimap::ScrollMap(int32_t dx, int32_t dy) -> void
{
    if (ScrollInPicture(ScrollX + dx, MapWidth, Zoom))
    {
        ScrollX += dx;
    }

    if (ScrollInPicture(ScrollY + dy, MapHeight, Zoom))
    {
        ScrollY += dy;
    }
}

auto MCMinimap::CanScroll(int32_t dx, int32_t dy) const -> bool
{
    return (dx != 0 && ScrollInPicture(ScrollX + dx, MapWidth, Zoom)) ||
           (dy != 0 && ScrollInPicture(ScrollY + dy, MapHeight, Zoom));
}

auto MCMinimap::SetScrollMapPosition(int32_t x, int32_t y) -> void
{
    const int32_t oldX = ScrollX;
    const int32_t oldY = ScrollY;
    ScrollY = y;
    ScrollX = x;
    const int32_t speed = TacticalInterface()->TacScrollSpeed;
    const int32_t stepX = oldX < x ? -speed : speed;
    const int32_t stepY = oldY < y ? -speed : speed;
    bool doneX = false;
    bool doneY = false;

    while (!doneX || !doneY)
    {
        if (!ScrollInPicture(ScrollX, MapWidth, Zoom))
        {
            ScrollX += stepX;
        }
        else
        {
            doneX = true;
        }

        if (!ScrollInPicture(ScrollY, MapHeight, Zoom))
        {
            ScrollY += stepY;
        }
        else
        {
            doneY = true;
        }
    }
}

namespace
{
    /// <summary>How far past the square a polygon's edge pixels are looked for.</summary>
    constexpr int32_t SquareMargin = 2;
    /// <summary>The colour the map's polygons leave out (VfxMapTransparent), and a pane copy that leaves it out.</summary>
    constexpr int32_t LeftOut = 0xff;
    constexpr int32_t CopyLeavingOut = 0x100 | LeftOut;

    MCKeptSquareCounts& KeptSquareTally()
    {
        static MCKeptSquareCounts counts;
        return counts;
    }

    bool& CheckingKeptSquare()
    {
        static bool on = false;
        return on;
    }

    /// <summary>
    /// Where a window's draws land: its own pixels, or a view's target's (moved by its origin, cut to its scissor);
    /// none for a view that is shut.
    /// </summary>
    struct MCLanding
    {
        /// <summary>The window holding the pixels.</summary>
        std::shared_ptr<MCWindow> Pixels;
        /// <summary>Where the window's pixel (0, 0) lies on it.</summary>
        int32_t OriginX = 0;
        int32_t OriginY = 0;
        /// <summary>The part of it the window draws on, inclusive.</summary>
        MCRect Clip{0, 0, -1, -1};
    };

    std::optional<MCLanding> LandingOf(const std::shared_ptr<MCWindow>& window)
    {
        if (window == nullptr)
        {
            return std::nullopt;
        }

        if (!window->View.has_value())
        {
            return MCLanding{.Pixels = window, .Clip = MCRect{0, 0, window->XMax, window->YMax}};
        }

        const MCView& view = *window->View;

        if (!view.Open() || view.Target == nullptr)
        {
            return std::nullopt;
        }

        return MCLanding{.Pixels = view.Target,
                         .OriginX = view.OriginX,
                         .OriginY = view.OriginY,
                         .Clip = MCRect{std::max(view.Scissor.X0, 0), std::max(view.Scissor.Y0, 0),
                                        std::min(view.Scissor.X1, view.Target->XMax),
                                        std::min(view.Scissor.Y1, view.Target->YMax)}};
    }

    /// <summary>
    /// Calls <paramref name="each"/>(row's pixels) for each row of the box <paramref name="box"/> of the window's
    /// pixels (window coordinates, inclusive), cut to its clip.
    /// </summary>
    template <typename Each> void EachLandedRow(const MCLanding& landing, const MCRect& box, Each&& each)
    {
        const int32_t x0 = std::max(box.X0 + landing.OriginX, landing.Clip.X0);
        const int32_t x1 = std::min(box.X1 + landing.OriginX, landing.Clip.X1);
        const int32_t y0 = std::max(box.Y0 + landing.OriginY, landing.Clip.Y0);
        const int32_t y1 = std::min(box.Y1 + landing.OriginY, landing.Clip.Y1);
        const std::span<uint8_t> pixels = landing.Pixels->Bytes();
        const auto stride = static_cast<size_t>(landing.Pixels->XMax + 1);

        for (int32_t y = y0; y <= y1 && x0 <= x1; y++)
        {
            each(pixels.subspan(static_cast<size_t>(y) * stride + static_cast<size_t>(x0),
                                static_cast<size_t>(x1 - x0 + 1)));
        }
    }

    /// <summary>The pixels of a box of a window's landing, row after row.</summary>
    std::vector<uint8_t> ReadLanded(const MCLanding& landing, const MCRect& box)
    {
        std::vector<uint8_t> bytes;
        EachLandedRow(landing, box,
                      [&bytes](std::span<uint8_t> row) { bytes.insert(bytes.end(), row.begin(), row.end()); });
        return bytes;
    }

    /// <summary>
    /// For the check: <paramref name="window"/> landing on a picture of its own as large as <paramref name="landing"/>'s,
    /// of pixels alike to none beside them.
    /// </summary>
    std::shared_ptr<MCWindow> WindowOnAnother(const MCWindow& window, const MCLanding& landing)
    {
        // (Each row starts a few colours on from the last, so neither rows nor columns are alike.)
        constexpr size_t RowStep = 3;
        constexpr size_t PixelStep = 7;
        const int32_t width = landing.Pixels->XMax + 1;
        const std::shared_ptr<MCWindow> picture = MCWindow::Make(width, landing.Pixels->YMax + 1);
        const std::span<uint8_t> bytes = picture->Bytes();

        for (size_t i = 0; i < bytes.size(); i++)
        {
            bytes[i] = static_cast<uint8_t>(i * PixelStep + i / static_cast<size_t>(width) * RowStep);
        }

        if (!window.View.has_value())
        {
            return picture;
        }

        auto view = std::make_shared<MCWindow>(window);
        view->View->Target = picture;
        return view;
    }
}

auto MCMinimap::KeptCounts() -> const MCKeptSquareCounts&
{
    return KeptSquareTally();
}

auto MCMinimap::CheckEveryFrame(bool on) -> void
{
    CheckingKeptSquare() = on;
}

auto MCMinimap::LayKeptSquare(const MCPane& frame) -> bool
{
    const std::shared_ptr<MCWindow> window = frame.Window.lock();
    const std::optional<MCLanding> landing = LandingOf(window);
    const MCWindow* fogPicture = DrawRevealedTacMap == 0 && TacticalInterface()->Battle().FogPort != nullptr
                                     ? &TacticalInterface()->Battle().FogPort->Bitmap()
                                     : nullptr;

    // The software renderer's pixels only (the frame's own, or a view's target's): a GPU's frame surface is drawn on the
    // GPU, the window's pixels not what shows.
    if (!landing.has_value() || landing->Pixels->Pixels == nullptr || MapPort == nullptr ||
        (MCRenderer::Hardware() != nullptr && MCRenderer::GpuDrawing() != MCGpuDrawing::Off &&
         MCRenderer::FrameSurfaceOf(*landing->Pixels) != nullptr) ||
        (DrawRevealedTacMap == 0 && fogPicture == nullptr))
    {
        _Kept->Valid = false;
        return false;
    }

    // The part of the window the picture can reach: the square and a margin, within the frame and the window. The
    // polygons place their vertices from the frame's corner cut to the window's (MCVfxPolygon's DrawPolygon).
    const int32_t cornerX = std::max(frame.X0, 0);
    const int32_t cornerY = std::max(frame.Y0, 0);
    const int32_t x0 = std::max(cornerX + Square.Left - SquareMargin, cornerX);
    const int32_t y0 = std::max(cornerY + Square.Top - SquareMargin, cornerY);
    const int32_t x1 = std::min({cornerX + Square.Left + Square.Side + SquareMargin, frame.X1, window->XMax});
    const int32_t y1 = std::min({cornerY + Square.Top + Square.Side + SquareMargin, frame.Y1, window->YMax});

    // A view's clip cutting into the square (as the frame and the view's own size leave it) is drawn directly: the
    // polygons drawn through it step over the edges it cuts, which the kept picture, drawn whole, doesn't.
    const MCRect square{std::max(cornerX + Square.Left, cornerX) + landing->OriginX,
                        std::max(cornerY + Square.Top, cornerY) + landing->OriginY,
                        std::min({cornerX + Square.Left + Square.Side, frame.X1, window->XMax}) + landing->OriginX,
                        std::min({cornerY + Square.Top + Square.Side, frame.Y1, window->YMax}) + landing->OriginY};
    const bool cut = square.X0 < landing->Clip.X0 || square.Y0 < landing->Clip.Y0 || square.X1 > landing->Clip.X1 ||
                     square.Y1 > landing->Clip.Y1;

    if (x1 < x0 || y1 < y0 || (window->View.has_value() && cut))
    {
        _Kept->Valid = false;
        return false;
    }

    const std::span<const uint8_t> fog = fogPicture != nullptr ? fogPicture->Bytes() : std::span<const uint8_t>();
    const MCKeptSquare::MCFrom from{.WindowWidth = window->XMax + 1,
                                    .WindowHeight = window->YMax + 1,
                                    .RegionX0 = x0,
                                    .RegionY0 = y0,
                                    .RegionX1 = x1,
                                    .RegionY1 = y1,
                                    .PaneX0 = frame.X0,
                                    .PaneY0 = frame.Y0,
                                    .PaneX1 = frame.X1,
                                    .PaneY1 = frame.Y1,
                                    .Left = Square.Left,
                                    .Top = Square.Top,
                                    .Side = Square.Side,
                                    .Zoom = Zoom,
                                    .ScrollX = ScrollX,
                                    .ScrollY = ScrollY,
                                    .MapWidth = MapWidth,
                                    .MapHeight = MapHeight,
                                    .MetersPerPixel = MetersPerPixel,
                                    .Revealed = DrawRevealedTacMap,
                                    .MapLeft = MCTerrain::MapTopLeft3d100.X,
                                    .MapTop = MCTerrain::MapTopLeft3d100.Y,
                                    .PerVertex = MCTerrain::OneOvermetersPerVertex,
                                    .Picture = &MapPort->Bitmap(),
                                    .PicturePixels = MapPort->Bitmap().Pixels.get(),
                                    .Fog = fog.data(),
                                    .FogBytes = fog.size()};
    MCKeptSquare& kept = *_Kept;
    MCKeptSquareCounts& counts = KeptSquareTally();
    // The pictures are the frame's window's size, the frame's pane on them: the polygons take their vertices from the
    // pane's corner as cut to its window, so they're drawn there as on the frame.
    const int32_t width = window->XMax + 1;
    const int32_t height = window->YMax + 1;
    const auto paneOn = [&](const std::shared_ptr<MCWindow>& picture)
    { return MCPane{picture, frame.X0, frame.Y0, frame.X1, frame.Y1}; };
    const auto make = [width, height](std::shared_ptr<MCWindow>& picture)
    {
        if (picture == nullptr || picture->XMax != width - 1 || picture->YMax != height - 1)
        {
            picture = MCWindow::Make(width, height);
        }
    };

    const bool pictureKept = kept.Valid && kept.From == from;
    const bool fogKept = pictureKept && std::ranges::equal(fog, kept.Fog);
    const MCRect region{x0, y0, x1, y1};

    if (!pictureKept)
    {
        make(kept.Picture);
        VfxPaneWipe(MCPane::Over(kept.Picture), LeftOut);
        DrawPicture(paneOn(kept.Picture));
        counts.Drawn++;
    }

    if (!fogKept)
    {
        make(kept.Drawn);
        std::ranges::copy(kept.Picture->Bytes(), kept.Drawn->Bytes().begin());
        DrawFog(paneOn(kept.Drawn));
        kept.Fog.assign(fog.begin(), fog.end());
        counts.FogDrawn += pictureKept ? 1 : 0;
    }
    else
    {
        counts.Kept++;
    }

    const auto layOn = [&](const std::shared_ptr<MCWindow>& on)
    { VfxPaneCopy(MCPane{kept.Drawn, x0, y0, x1, y1}, 0, 0, MCPane{on, x0, y0, x1, y1}, 0, 0, CopyLeavingOut); };
    layOn(window);
    kept.From = from;
    kept.Valid = true;

    if (CheckingKeptSquare())
    {
        // Every frame laid, kept or drawn again: what's laid on a picture, against the picture and fog drawn as the
        // original draws them on one like it (not on the screen, whose draws may be held back: MCKeptScreen).
        const std::shared_ptr<MCWindow> laidOn = WindowOnAnother(*window, *landing);
        const std::shared_ptr<MCWindow> drawnOn = WindowOnAnother(*window, *landing);
        const std::vector<uint8_t> under = ReadLanded(*LandingOf(laidOn), region);
        layOn(laidOn);
        DrawPicture(paneOn(drawnOn));
        DrawFog(paneOn(drawnOn));
        const std::vector<uint8_t> laid = ReadLanded(*LandingOf(laidOn), region);
        const std::vector<uint8_t> drawn = ReadLanded(*LandingOf(drawnOn), region);
        counts.Checked++;

        if (const auto [at, other] = std::ranges::mismatch(laid, drawn); at != laid.end() && counts.Different++ == 0)
        {
            // The region as it landed: its rows cut to the landing's clip.
            const int32_t landedX0 = std::max(x0 + landing->OriginX, landing->Clip.X0);
            const int32_t landedX1 = std::min(x1 + landing->OriginX, landing->Clip.X1);
            const int32_t landedY0 = std::max(y0 + landing->OriginY, landing->Clip.Y0);
            const auto index = static_cast<int32_t>(at - laid.begin());
            size_t differing = 0;

            for (size_t i = 0; i < laid.size(); i++)
            {
                differing += laid[i] != drawn[i] ? 1 : 0;
            }

            const int32_t across = std::max(landedX1 - landedX0 + 1, 1);
            counts.First =
                std::format("square ({}, {}) side {} on the pane ({}, {})..({}, {}); region ({}, {})..({}, {}), "
                            "landed at origin ({}, {}) clip {}..{} x {}..{}; {} of {} bytes; the first at "
                            "the target's ({}, {}): laid {:#04x}, drawn {:#04x}, under {:#04x}",
                            Square.Left, Square.Top, Square.Side, frame.X0, frame.Y0, frame.X1, frame.Y1, x0, y0, x1,
                            y1, landing->OriginX, landing->OriginY, landing->Clip.X0, landing->Clip.X1,
                            landing->Clip.Y0, landing->Clip.Y1, differing, laid.size(), landedX0 + index % across,
                            landedY0 + index / across, *at, *other, under[static_cast<size_t>(index)]);
        }
    }

    return true;
}

auto MCMinimap::DrawPicture(const MCPane& pane) -> void
{
    const int32_t squareLeft = Square.Left;
    const int32_t squareTop = Square.Top;
    const int32_t squareRight = squareLeft + Square.Side;
    const int32_t squareBottom = squareTop + Square.Side;

    // The map picture, scrolled and zoomed, mapped onto the map area.
    const int32_t halfWidth = MapWidth >> 1;
    const int32_t halfHeight = MapHeight >> 1;
    const int32_t zoomedHalfWidth = halfWidth / Zoom;
    const int32_t zoomedHalfHeight = halfHeight / Zoom;
    const int32_t left = ((ScrollX - zoomedHalfWidth) + halfWidth) * 0x10000;
    const int32_t right = ((ScrollX - halfWidth) + zoomedHalfWidth + MapWidth) * 0x10000;
    const int32_t top = ((ScrollY - zoomedHalfHeight) + halfHeight) * 0x10000;
    const int32_t bottom = ((ScrollY - halfHeight) + zoomedHalfHeight + MapHeight) * 0x10000;
    std::array<MCScreenVertex, 4> vertices{};
    vertices[0] = {squareLeft, squareTop, 0, left, top, 0};
    vertices[1] = {squareRight, squareTop, 0, right, top, 0};
    vertices[2] = {squareRight, squareBottom, 0, right, bottom, 0};
    vertices[3] = {squareLeft, squareBottom, 0, left, bottom, 0};
    VfxMapPolygon(pane, vertices, MapPort->Bitmap(), VfxMapTransparent);
}

auto MCMinimap::DrawFog(const MCPane& pane) -> void
{
    const int32_t squareLeft = Square.Left;
    const int32_t squareTop = Square.Top;
    const int32_t squareRight = squareLeft + Square.Side;
    const int32_t squareBottom = squareTop + Square.Side;
    std::array<MCScreenVertex, 4> vertices{};

    if (DrawRevealedTacMap == 0)
    {
        // The fog of war: the visible bits, one texel per vertex, over the same area.
        const auto cornerLeft = static_cast<float>(squareLeft);
        const auto cornerTop = static_cast<float>(squareTop);
        const auto cornerRight = static_cast<float>(squareRight);
        const auto cornerBottom = static_cast<float>(squareBottom);
        std::array<MCVector3D, 4> corners = {
            MCVector3D(cornerLeft, cornerTop, 0.0f), MCVector3D(cornerRight, cornerTop, 0.0f),
            MCVector3D(cornerRight, cornerBottom, 0.0f), MCVector3D(cornerLeft, cornerBottom, 0.0f)};
        std::array<int32_t, 4> u{};
        std::array<int32_t, 4> v{};

        for (size_t i = 0; i < corners.size(); i++)
        {
            TacMapToWorld(corners[i], true);
            const float column = (corners[i].X - MCTerrain::MapTopLeft3d100.X) * MCTerrain::OneOvermetersPerVertex;
            const float row = (MCTerrain::MapTopLeft3d100.Y - corners[i].Y) * MCTerrain::OneOvermetersPerVertex;
            u[i] = static_cast<int32_t>(column * 65536.0 + 0.5);
            v[i] = static_cast<int32_t>(row * 65536.0 + 0.5);
        }

        vertices[0] = {squareLeft, squareTop, 0, u[0] + 0x20000, v[0] + 0x10000, 0};
        vertices[1] = {squareRight, squareTop, 0, u[1] - 0x10000, v[1] + 0x10000, 0};
        vertices[2] = {squareRight, squareBottom, 0, u[2] - 0x10000, v[2] - 0x10000, 0};
        vertices[3] = {squareLeft, squareBottom, 0, u[3] + 0x10000, v[3] - 0x20000, 0};
        VfxMapPolygon(pane, vertices, TacticalInterface()->Battle().FogPort->Bitmap(), VfxMapTransparent);
    }
}

auto MCMinimap::Draw(MCPane& frame) -> void
{
    // The square, as a pane on the frame's window.
    MapPane =
        MCPane{frame.Window, Square.Left, Square.Top, Square.Left + Square.Side - 1, Square.Top + Square.Side - 1};

    // Port-only (Redux HD; the software renderer): the picture and its fog laid from the kept square while what they're
    // drawn from is as it was (KeepSquare); drawn, and kept, otherwise.
    if (!LayKeptSquare(frame))
    {
        DrawPicture(frame);
        DrawFog(frame);
    }

    // What each camera window sees, as a rectangle in its colour.
    for (int32_t windowNum = 0; windowNum < 4; windowNum++)
    {
        // Port fix: the original read four windows whatever the terrain's NumberOfWindows.
        const std::shared_ptr<MCTerrainWindow> window = Terrain()->GetTerrainWindow(windowNum);
        const std::shared_ptr<MCCamera> camera = window != nullptr ? window->Camera.lock() : nullptr;

        if (camera == nullptr || !camera->Active)
        {
            continue;
        }

        const std::shared_ptr<MCViewWindow> view = camera->View();
        const MCVector2D screenTopLeft(0.0f, 0.0f);
        // Port: the corners of the world surface the view shows (its size follows the zoom).
        const MCVector2D screenBottomRight(static_cast<float>(view->WorldWidth()),
                                           static_cast<float>(view->WorldHeight()));
        MCVector3D topLeft;
        MCVector3D bottomRight;
        camera->InverseProject(screenTopLeft, topLeft);
        camera->InverseProject(screenBottomRight, bottomRight);
        WorldToTacMap(topLeft, true);
        WorldToTacMap(bottomRight, true);
        uint8_t color = 0x1f;

        switch (camera->CameraId)
        {
            case 1:
                color = 0xef;
                break;
            case 2:
                color = 0xb;
                break;
            case 3:
                color = 0xf2;
                break;
            case 4:
                color = 0xc;
                break;
        }

        MCPane& pane = MapPane;
        const auto paneLeft = static_cast<float>(pane.X0);
        const auto paneTop = static_cast<float>(pane.Y0);
        const auto x0 = static_cast<int32_t>(topLeft.X - paneLeft);
        const auto y0 = static_cast<int32_t>(topLeft.Y - paneTop);
        const auto x1 = static_cast<int32_t>(bottomRight.X - paneLeft);
        const auto y1 = static_cast<int32_t>(bottomRight.Y - paneTop);
        VfxLineDraw(pane, x0, y1, x1, y1, color);
        VfxLineDraw(pane, x1, y0, x1, y1, color);
        VfxLineDraw(pane, x1, y0, x0, y0, color);
        VfxLineDraw(pane, x0, y0, x0, y1, color);
    }

    DrawObjects();
}

auto MCMinimap::DrawObjects() -> void
{
    // (The markers' blink is stepped by UpdateMapPage, and the objectives' areas revealed by RevealObjectives: the
    // original did both here.)

    // The home side's pending objectives that have a position: a numbered dot.
    DrawObjectiveMarkers(*this, OutlineObjectiveNumbers());

    // The sensor contacts: a dot (dark when not identified), and with the ranges on, the unit's sensor range.
    const int32_t homeAlignment = HomeTeam()->Alignment;
    std::vector<std::shared_ptr<MCBigGameObject>> contacts = HomeTeam()->GetSensorContacts();

    for (const std::shared_ptr<MCBigGameObject>& obj : contacts)
    {
        int tagged = 0;
        obj->GetContactType(HomeTeam()->Id, tagged);

        if (obj->GetAwake() == 0 || obj->IsDisabled() != 0 || obj->InTransport() != 0)
        {
            continue;
        }

        const bool mover = IsMoverClass(obj->ObjectClass);

        if (mover && obj->GetPilot()->Status == 2)
        {
            continue;
        }

        // Port-only (Redux HD): a match map's third side's identified in its colour: cyan on the home side, orange
        // against it.
        const auto [xPos, yPos] = MapPixel(*this, obj->GetPosition());
        AGEllipseFill(MapPane, xPos, yPos, 2, 2, tagged == 0 ? 10 : ThirdSideColor(*obj, homeAlignment).value_or(0xcf));

        if (ShowRanges && mover)
        {
            DrawSensorRange(*this, *obj, xPos, yPos, homeAlignment, tagged != 0);
        }
    }

    // The contacts in line of sight (mechs and vehicles).
    contacts = HomeTeam()->GetLosContacts();

    for (const std::shared_ptr<MCBigGameObject>& obj : contacts)
    {
        if (static_cast<int32_t>(obj->ObjectClass) <= 1 || obj->ObjectClass >= MCObjectClass::Elemental ||
            obj->GetAwake() == 0 || obj->IsDisabled() != 0 || obj->InTransport() != 0 || obj->GetPilot()->Status == 2)
        {
            continue;
        }

        const auto [xPos, yPos] = MapPixel(*this, obj->GetPosition());
        AGEllipseFill(MapPane, xPos, yPos, 2, 2, ThirdSideColor(*obj, homeAlignment).value_or(0xcf));

        if (ShowRanges)
        {
            DrawSensorRange(*this, *obj, xPos, yPos, homeAlignment, true);
        }
    }

    if (ShowRanges)
    {
        // The home side's other sensors (not artillery's), then the enemy's revealed sensor buildings.
        for (const std::weak_ptr<MCSensorSystem>& link : HomeTeam()->Sensors())
        {
            const std::shared_ptr<MCSensorSystem> sensor = link.lock();

            if (sensor->Enabled() == 0 || LockObject(sensor->Owner)->ObjectClass == MCObjectClass::Artillery)
            {
                continue;
            }

            const float range = (sensor->GetSkilledRange() / MetersPerPixel) * WorldUnitsPerMeter;

            if (range <= 0.0)
            {
                continue;
            }

            // Port-only (Redux HD): a match map's third side's, alongside the home side, in its colour.
            const std::shared_ptr<MCGameObject> owner = LockObject(sensor->Owner);
            const uint8_t color =
                sensor->Multiplier < 1.0 ? 0xec : ThirdSideColor(*owner, homeAlignment).value_or(0x1f);
            const auto [xPos, yPos] = MapPixel(*this, owner->GetPosition());
            const auto radius = static_cast<int32_t>(range);
            AGEllipseDraw(MapPane, xPos, yPos, radius, radius, color);
        }

        std::shared_ptr<MCTeam> enemy = HomeTeam() == InnerSphereTeam() ? ClanTeam() : InnerSphereTeam();

        for (const std::weak_ptr<MCSensorSystem>& link : enemy->Sensors())
        {
            const std::shared_ptr<MCSensorSystem> sensor = link.lock();

            if (LockObject(sensor->Owner)->IsBuilding() == 0 || sensor->Enabled() == 0 ||
                LockObject(sensor->Owner)->IsRevealed() == 0)
            {
                continue;
            }

            const float range = (sensor->GetSkilledRange() / MetersPerPixel) * WorldUnitsPerMeter;

            if (range <= 0.0)
            {
                continue;
            }

            const auto [xPos, yPos] = MapPixel(*this, LockObject(sensor->Owner)->GetPosition());
            const uint8_t color = sensor->Multiplier < 1.0 ? 0xf2 : 0xef;
            const auto radius = static_cast<int32_t>(range);
            AGEllipseDraw(MapPane, xPos, yPos, radius, radius, color);
        }
    }

    // The home side's mechs; the selected ones last, on top.
    std::shared_ptr<MCObjectList> mechList = HomeTeam() == InnerSphereTeam() ? InnerSphereMechList() : ClanMechList();
    std::vector<std::pair<int32_t, int32_t>> selected;

    for (std::shared_ptr<MCBaseObject> node : *mechList)
    {
        const auto obj = std::static_pointer_cast<MCGameObject>(node);

        if (obj->GetAwake() == 0 || obj->IsDisabled() != 0)
        {
            continue;
        }

        const std::pair<int32_t, int32_t> pixel = MapPixel(*this, obj->GetPosition());

        if (!TacticalInterface()->IsSelected(obj->PartId))
        {
            // Port-only (Redux HD): a match map's third side's, alongside the home side, in its colour.
            AGEllipseFill(MapPane, pixel.first, pixel.second, 2, 2, ThirdSideColor(*obj, homeAlignment).value_or(0xf));
        }
        else
        {
            selected.push_back(pixel);
        }
    }

    for (const auto& [xPos, yPos] : selected)
    {
        AGEllipseFill(MapPane, xPos, yPos, 2, 2, 0xb);
    }

    // Port-only (Redux HD): the co-op players' marks, over their units.
    DrawMarks(*this);

    // Artillery strikes: the home side's, and the enemy's in their last 4 seconds, blinking.
    std::shared_ptr<MCObjectList> defaultList = ObjectList()->FindList(MCObjectQueue::DefaultListName);

    if (defaultList == nullptr)
    {
        return;
    }

    for (std::shared_ptr<MCBaseObject> node : *defaultList)
    {
        if (node->ObjectClass != MCObjectClass::Artillery)
        {
            continue;
        }

        const auto strike = std::static_pointer_cast<MCArtillery>(node);
        const bool ours = strike->GetAlignment() == HomeTeam()->Alignment;

        if (!ours && strike->TimeToImpact >= 4.0)
        {
            continue;
        }

        const auto [xPos, yPos] = MapPixel(*this, strike->GetPosition());
        auto& type = static_cast<MCArtilleryType&>(*strike->GetObjectType());
        const auto diameter = static_cast<int32_t>(static_cast<int32_t>(type.NominalMinorRange) * 2);
        auto dotSize = static_cast<int32_t>(static_cast<float>(diameter) / MetersPerPixel);
        int32_t ring = 0;

        if (dotSize == 0)
        {
            // Too small to see: a dot, and while the strike is live, its sensor range.
            dotSize = 2;

            if (strike->TimeToImpact < 0.0)
            {
                int32_t range = 0;

                if (strike->SensorSystem.lock() != nullptr)
                {
                    range = static_cast<int32_t>(strike->SensorSystem.lock()->GetSkilledRange());
                }

                range = static_cast<int32_t>(static_cast<float>(range) / MetersPerPixel);
                ring = static_cast<int32_t>(static_cast<float>(range) * WorldUnitsPerMeter);
            }
        }

        if (MarkersLit)
        {
            continue;
        }

        uint8_t fill = 0xcf;

        if (ours)
        {
            if (ring > 0)
            {
                AGEllipseDraw(MapPane, xPos, yPos, ring, ring,
                              strike->SensorSystem.lock()->Multiplier < 1.0 ? 0xec : 0x1f);
            }

            fill = 0xf;
        }
        else if (ring > 0)
        {
            AGEllipseDraw(MapPane, xPos, yPos, ring, ring, strike->SensorSystem.lock()->Multiplier < 1.0 ? 0xf2 : 0xef);
        }

        AGEllipseFill(MapPane, xPos, yPos, dotSize, dotSize, fill);
    }
}

auto MCMinimap::StepBlink() -> void
{
    // Markers blink five times a second.
    MarkerBlinkTime = FrameLength + MarkerBlinkTime;

    if (MarkerBlinkTime > MarkerBlinkSeconds)
    {
        MarkerBlinkTime = 0.0f;
        MarkersLit = !MarkersLit;
    }
}
