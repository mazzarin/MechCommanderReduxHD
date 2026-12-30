#include "stdafx.h"
#include "window/MapPanel.h"
#include "PlaceObjectTool.h"
#include "BuildingSettingsEdit.h"
#include "EditorPalette.h"
#include "MapDocument.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "ToolFactory.h"
#include "resource.h"

#include <cmath>
#include <format>
#include <utility>

namespace
{
    /// <summary>A drag's rows are a multiple of this many pixels, as Windows' bitmaps are.</summary>
    constexpr int32_t ROW_STEP = 4;
    constexpr size_t PALETTE_COLORS = 256;
    constexpr uint32_t OPAQUE_PIXEL = 0xff000000;

    /// <summary>The menus' commands that are the view's own.</summary>
    constexpr UINT VIEW_COMMANDS[] = {
        ID_UNDO,
        ID_REDO,
        ID_EDIT_CUT,
        ID_EDIT_COPY,
        ID_EDIT_PASTE,
        ID_EDIT_PASTE_NO_GROUND,
        ID_EDIT_DUPLICATE,
        ID_SELECT_ALL,
        ID_VIEW_GRIDLINES,
        ID_TOGGLE_CELLS,
        ID_VIEW_ZOOM_IN,
        ID_VIEW_ZOOM_OUT,
        ID_TOOLS_SELECT,
        ID_TOOLS_SELECT_AREA,
        ID_TOOLS_DRAG_VIEW,
        ID_TOOLS_ZOOM_IN,
        ID_TOOLS_ZOOM_OUT,
        ID_TOOLS_SPRAY_TREES,
        ID_TOOLS_ERASE,
        ID_TOOLS_ROTATE,
        ID_TOOLS_RAISE_VERTEX,
        ID_TOOLS_LOWER_VERTEX,
        ID_TOOLS_MAKE_HILLY,
        ID_TOOLS_FLATTEN,
        ID_TOOLS_LINK_BUILDINGS,
        ID_TOOLS_UNLINK_BUILDINGS,
        ID_TOOLS_DAMAGE,
        ID_TOOLS_REPAIR,
        ID_RAISE,
        ID_LOWER,
        ID_PREVIOUS_FRAME,
        ID_NEXT_FRAME,
        ID_MISSION_DROP_ZONES_TEAM_1,
        ID_MISSION_DROP_ZONES_TEAM_2,
        ID_ALLIED,
        ID_ENEMY,
        ID_NEUTRAL,
        ID_THIRD_SIDE,
        ID_ROTATE_BUILDING,
        ID_LINK_BUILDINGS_TO_THIS,
        ID_LINK_TO_CONTROL,
        ID_REMOVE_LINKS,
        ID_KEY_ESCAPE,
    };

    ToolKeys keysOf(SDL_Keymod held)
    {
        // Command adds to a selection on the Mac as Control does elsewhere.
        const bool adds = (held & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
        return ((held & SDL_KMOD_SHIFT) != 0 ? MK_SHIFT : 0u) | (adds ? MK_CONTROL : 0u);
    }

    int32_t roundUp(int32_t value)
    {
        return (value + ROW_STEP - 1) / ROW_STEP * ROW_STEP;
    }
}

MapPanel::MapPanel(SDL_Renderer& renderer, MapPanelOwner& owner) : _renderer(renderer), _owner(owner)
{
    setEditorWindowHost(static_cast<EditorWindowHost&>(*this));
}

MapPanel::~MapPanel()
{
    setEditorWindowHost(std::nullopt);
    delete tool;
}

void MapPanel::setPlace(const SDL_Rect& place, int32_t pixelScale)
{
    if (SDL_RectsEqual(&place, &_place) && pixelScale == _pixelScale)
    {
        return;
    }

    _place = place;
    _pixelScale = pixelScale;
    // A part of a map's pixel at the edge counts as one.
    bitsWidth = roundUp((place.w + pixelScale - 1) / pixelScale);
    bitsHeight = roundUp((place.h + pixelScale - 1) / pixelScale);
    _texture.reset();
    scrollBy({0, 0});
}

CSize MapPanel::mapArea() const
{
    return {(_place.w + _pixelScale - 1) / _pixelScale, (_place.h + _pixelScale - 1) / _pixelScale};
}

bool MapPanel::contains(SDL_FPoint point) const
{
    return point.x >= static_cast<float>(_place.x) && point.x < static_cast<float>(_place.x + _place.w) &&
           point.y >= static_cast<float>(_place.y) && point.y < static_cast<float>(_place.y + _place.h);
}

CPoint MapPanel::toMap(SDL_FPoint point) const
{
    return {static_cast<int>(std::floor((point.x - static_cast<float>(_place.x)) / static_cast<float>(_pixelScale))),
            static_cast<int>(std::floor((point.y - static_cast<float>(_place.y)) / static_cast<float>(_pixelScale)))};
}

bool MapPanel::cursorOnMap(POINT& cursor) const
{
    cursor = toMap(_pointer);
    return true;
}

bool MapPanel::drawsCursor() const
{
    return cursorInView && contains(_pointer);
}

void MapPanel::start()
{
    showCells = false;
    scrollToMiddle();
}

void MapPanel::letGo()
{
    if (map() != nullptr)
    {
        selectTool(false, ID_TOOLS_SELECT);
    }

    clickedObject = nullptr;
    cursorInView = false;
    _isScrollingAtEdge = false;
}

std::expected<void, std::string> MapPanel::paint()
{
    // A drag held at the edge goes on scrolling, and takes what comes under the pointer.
    const bool scrolls = dragging && scrollAtEdge(toMap(_pointer));
    _isScrollingAtEdge = scrolls;
    _isStale = false;
    _pixels.resize(static_cast<size_t>(bitsWidth) * static_cast<size_t>(bitsHeight));
    bits = _pixels.data();
    HDC__ canvas(bits, bitsWidth, bitsHeight, {editorPalette->bitmapInfo->bmiColors, PALETTE_COLORS});
    drawMap(&canvas);

    if (_texture == nullptr)
    {
        _texture.reset(SDL_CreateTexture(&_renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, bitsWidth,
                                         bitsHeight));

        if (_texture == nullptr || !SDL_SetTextureScaleMode(_texture.get(), SDL_SCALEMODE_NEAREST))
        {
            return std::unexpected(
                std::format("the map's texture of {} x {} can't be made: {}", bitsWidth, bitsHeight, SDL_GetError()));
        }
    }

    std::array<uint32_t, PALETTE_COLORS> colors{};

    for (size_t i = 0; i < colors.size(); i++)
    {
        const RGBQUAD& color = editorPalette->bitmapInfo->bmiColors[i];
        colors[i] = OPAQUE_PIXEL | static_cast<uint32_t>(color.rgbRed) << 16 |
                    static_cast<uint32_t>(color.rgbGreen) << 8 | color.rgbBlue;
    }

    void* rows = nullptr;
    int pitch = 0;

    if (!SDL_LockTexture(_texture.get(), nullptr, &rows, &pitch))
    {
        return std::unexpected(std::format("the map's texture can't be written: {}", SDL_GetError()));
    }

    for (int32_t y = 0; y < bitsHeight; y++)
    {
        const uint8_t* from = &_pixels[static_cast<size_t>(y) * static_cast<size_t>(bitsWidth)];
        auto* to = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(rows) + static_cast<ptrdiff_t>(y) * pitch);
        std::transform(from, from + bitsWidth, to, [&](uint8_t pixel) { return colors[pixel]; });
    }

    SDL_UnlockTexture(_texture.get());

    if (scrolls)
    {
        moveTo(toMap(_pointer), keysOf(_held));
    }

    return {};
}

std::expected<void, std::string> MapPanel::draw()
{
    if (map() == nullptr || _place.w <= 0 || _place.h <= 0)
    {
        return {};
    }

    if (_isStale || _isScrollingAtEdge)
    {
        if (auto painted = paint(); !painted)
        {
            return painted;
        }
    }

    // What of the last row and column is beyond the panel is cut off.
    const SDL_FRect part{0.0f, 0.0f, static_cast<float>(_place.w) / static_cast<float>(_pixelScale),
                         static_cast<float>(_place.h) / static_cast<float>(_pixelScale)};
    SDL_FRect to{};
    SDL_RectToFRect(&_place, &to);

    if (!SDL_RenderTexture(&_renderer, _texture.get(), &part, &to))
    {
        return std::unexpected(std::format("the map can't be drawn: {}", SDL_GetError()));
    }

    return {};
}

void MapPanel::pointerMoved(SDL_FPoint point, SDL_Keymod held)
{
    // A drag goes on outside the map, where the pointer is the system's.
    _isStale = _isStale || contains(point) != contains(_pointer);
    _pointer = point;
    _held = held;

    if (map() == nullptr)
    {
        return;
    }

    // Back where it left, the map has no pointer in it until it's drawn again.
    _isStale = _isStale || !cursorInView;
    cursorInView = true;

    if (const CPoint at = toMap(point); hasMoved(at))
    {
        _owner.showPlace(placeTexts(at));
        moveTo(at, keysOf(held));
    }
}

void MapPanel::pointerLeft()
{
    if (cursorInView && !dragging)
    {
        cursorInView = false;
        _isStale = true;
    }
}

void MapPanel::pressed(SDL_FPoint point, SDL_Keymod held)
{
    _pointer = point;
    _held = held;

    if (map() != nullptr)
    {
        _owner.showDelta(press(toMap(point), keysOf(held)));
    }
}

void MapPanel::released()
{
    if (dragging)
    {
        MapView::endDrag();
    }

    _isScrollingAtEdge = false;
}

void MapPanel::holdMouse(bool hold)
{
    // A drag goes on beyond the window for as long as the button is down.
    if (!SDL_CaptureMouse(hold))
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "The map editor can't hold the mouse: %s", SDL_GetError());
    }
}

std::optional<PopupMenu> MapPanel::menuAt(SDL_FPoint point, bool isMatch)
{
    if (map() == nullptr || dragging || isPicking() || !clickForMenu(toMap(point)))
    {
        return std::nullopt;
    }

    return popupOf(clickedObject, isMatch ? IDR_TEAM_MISSION_POPUP : IDR_MISSION_POPUP,
                   isMatch ? IDR_TEAM_BUILDING_POPUP : IDR_BUILDING_POPUP);
}

void MapPanel::scrolled(float x, float y)
{
    const auto whole = [this](float pixels)
    { return static_cast<LONG>(std::lround(pixels / static_cast<float>(_pixelScale))); };
    scrollBy({whole(x), whole(y)});
}

void MapPanel::zoomAt(SDL_FPoint point, bool zoomIn)
{
    const UINT id = zoomIn ? ID_VIEW_ZOOM_IN : ID_VIEW_ZOOM_OUT;

    if (map() == nullptr || !canTake(id))
    {
        return;
    }

    // By the place on the ground: the zooms round its height each in their own way.
    EditorMap& editorMap = *map();
    const CPoint at = toMap(point);
    int32_t x = 0;
    int32_t y = 0;
    int32_t height = 0;
    editorMap.viewToMap(origin.x + at.x, origin.y + at.y, &x, &y, &height);
    const int32_t tileBefore = tileWorldWidth;
    command(id);

    if (tileWorldWidth == tileBefore)
    {
        return;
    }

    x = x * tileWorldWidth / tileBefore;
    y = y * tileWorldWidth / tileBefore;
    int32_t viewX = 0;
    int32_t viewY = 0;
    editorMap.mapToView(x, y, editorMap.terrainHeight(x, y), &viewX, &viewY);
    scrollBy({viewX - origin.x - at.x, viewY - origin.y - at.y});
}

MapPanel::Bar MapPanel::bar(bool isAcross) const
{
    const CSize area = mapArea();
    const auto shown = static_cast<float>(isAcross ? area.cx : area.cy);
    const auto range = static_cast<float>((std::max)(isAcross ? _scroll.range.cx : _scroll.range.cy, LONG{0}));
    const auto position = static_cast<float>(isAcross ? _scroll.position.x : _scroll.position.y);
    return {.start = (std::min)(position, range) / (range + shown), .length = shown / (range + shown)};
}

void MapPanel::moveBar(bool isAcross, float start)
{
    const CSize area = mapArea();
    const auto whole = static_cast<float>(isAcross ? area.cx + _scroll.range.cx : area.cy + _scroll.range.cy);
    POINT position = _scroll.position;
    (isAcross ? position.x : position.y) = static_cast<LONG>(std::lround(start * whole));
    scrollTo(position);
}

void MapPanel::showScroll(const ViewScroll& scroll)
{
    _scroll = scroll;
    _isStale = true;
}

void MapPanel::zoom(bool zoomIn, const POINT& centre)
{
    zoomed(zoomIn);
    centreOn(centre);
}

bool MapPanel::doCommand(UINT id)
{
    // As in the MFC view: with no map there's none to take one, and a tool in use takes only its own.
    if (map() == nullptr || !canTake(id))
    {
        return hasCommand(id);
    }

    return command(id);
}

MoverObject* MapPanel::unitAt(SDL_FPoint point) const
{
    return map() != nullptr ? static_cast<MoverObject*>(unitNear(toMap(point))) : nullptr;
}

UINT MapPanel::settingsAt(SDL_FPoint point)
{
    return map() != nullptr ? MapView::settingsAt(toMap(point)) : 0;
}

MoverObject* MapPanel::unitOfMenu() const
{
    return clickedObject != nullptr && isMoverClass(objectIdClass(clickedObject->id))
               ? static_cast<MoverObject*>(clickedObject)
               : nullptr;
}

MCOptionalRef<EditorObject> MapPanel::buildingOfMenu() const
{
    return clickedObject != nullptr && BuildingSettingsEdit::isFor(*map(), *clickedObject)
               ? MCOptionalRef<EditorObject>(*clickedObject)
               : std::nullopt;
}

bool MapPanel::hasCommand(UINT id)
{
    return std::ranges::contains(VIEW_COMMANDS, id) || (id >= TERRAIN_COMMANDS && id <= TERRAIN_COMMANDS_END) ||
           (id >= OVERLAY_COMMANDS && id <= OVERLAY_COMMANDS_LAST) ||
           (id >= ID_MISSION_TIME_OF_DAY_DAY && id <= ID_MISSION_TIME_OF_DAY_NIGHT) ||
           (id >= ID_MISSION_WEATHER_CLEAR && id <= ID_MISSION_WEATHER_BLIZZARD);
}

CommandState MapPanel::stateOfCommand(UINT id)
{
    return map() != nullptr ? stateOf(id) : CommandState{.isEnabled = false};
}

SDL_FPoint MapPanel::pointOfCell(int32_t col, int32_t row) const
{
    const POINT centre = PlaceObjectTool::cellCentreView(*map(), col, row);
    const auto x = static_cast<float>(centre.x - origin.x);
    const auto y = static_cast<float>(centre.y - origin.y);
    const auto scale = static_cast<float>(_pixelScale);
    return {(x + 0.5f) * scale + static_cast<float>(_place.x), (y + 0.5f) * scale + static_cast<float>(_place.y)};
}
