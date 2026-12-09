#include "stdafx.h"
#include "terrain/MCMinimap.h"
#include "camera/MCCamera.h"
#include "engine/MCFont.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiPort.h"
#include "iface/MCBattleModel.h"
#include "iface/MCClassicWords.h"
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
    /// <summary>The most the map zooms in.</summary>
    constexpr int32_t MostZoom = 8;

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

            // Port-only (Redux HD): in CLASSIC, in the menus' letters (MCClassicWords), with no outline under them.
            if (MCClassicWords::Take(ObjectiveNumberColor, number, map.FrameScreenX + map.MapPane.X0 + xPos,
                                     map.FrameScreenY + map.MapPane.Y0 + yPos, MCClassicWords::MCLook::Number))
            {
                continue;
            }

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

MCMinimap::MCMinimap() = default;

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

auto MCMinimap::Draw(MCPane& frame, int32_t screenX, int32_t screenY) -> void
{
    FrameScreenX = screenX;
    FrameScreenY = screenY;

    // The square, as corners and as a pane on the frame's window.
    const int32_t squareLeft = Square.Left;
    const int32_t squareTop = Square.Top;
    const int32_t squareRight = squareLeft + Square.Side;
    const int32_t squareBottom = squareTop + Square.Side;
    MapPane = MCPane{frame.Window, squareLeft, squareTop, squareRight - 1, squareBottom - 1};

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
    VfxMapPolygon(frame, vertices, MapPort->Bitmap(), VfxMapTransparent);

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
        VfxMapPolygon(frame, vertices, TacticalInterface()->Battle().FogPort->Bitmap(), VfxMapTransparent);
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
            DrawSensorRange(*this, *(obj.get()), xPos, yPos, homeAlignment, tagged != 0);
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
            DrawSensorRange(*this, *(obj.get()), xPos, yPos, homeAlignment, true);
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
