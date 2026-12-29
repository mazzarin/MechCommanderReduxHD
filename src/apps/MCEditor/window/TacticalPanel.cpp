#include "stdafx.h"
#include "window/TacticalPanel.h"
#include "EditorMap.h"
#include "EditorPalette.h"
#include "MapDocument.h"
#include "TacticalMapShape.h"

#include <cmath>
#include <format>

namespace
{
    constexpr int32_t PIXEL_BYTES = 4;

    std::unexpected<std::string> failed(std::string_view what)
    {
        return std::unexpected(std::format("the tactical map can't be {}: {}", what, SDL_GetError()));
    }
}

void TacticalPanel::setPlace(const SDL_Rect& place, float scale)
{
    const auto margin = static_cast<LONG>(std::lround(static_cast<float>(TACTICAL_MARGIN) * scale));
    _area = {place.x + margin, place.y + margin, place.x + place.w - margin, place.y + place.h - margin};
    _scale = scale;
    _shown = tacticalMapPlace(_size, _area);
}

void TacticalPanel::setView(const RECT& view)
{
    _view = tacticalViewRect(view);
}

void TacticalPanel::refresh()
{
    _hd.mapChanged();
    // Each change starts the wait again, and the HD map stays until the next is drawn.
    _hdAt.reset();
    _isStale = _isStale || !_hd.isDrawn();
}

void TacticalPanel::drop()
{
    _hd.drop();
    refresh();
}

void TacticalPanel::tick(MapDocument& document, uint64_t now, bool isDragging)
{
    if (_hd.isDone() && _hd.take())
    {
        _isStale = true;
    }

    if (!_hd.isStale() || document.map == nullptr)
    {
        return;
    }

    if (!_hdAt.has_value())
    {
        _hdAt = now + HdTacticalMap::DELAY;
    }

    if (now < *_hdAt || isDragging || _hd.isBusy())
    {
        return;
    }

    _hdAt.reset();
    // Its thread wakes the window, which may be waiting for something to happen.
    const auto wake = []
    {
        SDL_Event event{};
        event.type = SDL_EVENT_USER;
        SDL_PushEvent(&event);
    };

    if (!_hd.start(document, tacticalMapSize(*document.map), wake))
    {
        _isStale = true;
    }
}

HdMap TacticalPanel::classicMap(EditorMap& map) const
{
    const auto width = static_cast<int32_t>(_size.cx);
    const auto height = static_cast<int32_t>(_size.cy);
    std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height), TACTICAL_CORNER_COLOR);
    const RGBQUAD* colors = editorPalette->bitmapInfo->bmiColors;
    map.drawTacticalMap(pixels.data(), width, height, reinterpret_cast<const uint8_t*>(colors));
    HdMap drawn{.size = CSize(width, height), .pixels = std::vector<uint32_t>(pixels.size())};
    std::ranges::transform(pixels, drawn.pixels.begin(),
                           [colors](uint8_t pixel)
                           {
                               const RGBQUAD& color = colors[pixel];
                               return static_cast<uint32_t>(color.rgbRed) << 16 |
                                      static_cast<uint32_t>(color.rgbGreen) << 8 | color.rgbBlue;
                           });
    return drawn;
}

std::expected<void, std::string> TacticalPanel::paint(EditorMap& map)
{
    _size = tacticalMapSize(map);
    _shown = tacticalMapPlace(_size, _area);
    const HdMap classic = _hd.isDrawn() ? HdMap() : classicMap(map);
    const HdMap& drawn = _hd.isDrawn() ? _hd.picture() : classic;
    const auto width = static_cast<int>(drawn.size.cx);
    const auto height = static_cast<int>(drawn.size.cy);
    _texture.reset(SDL_CreateTexture(&_renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STATIC, width, height));

    if (_texture == nullptr || !SDL_UpdateTexture(_texture.get(), nullptr, drawn.pixels.data(), width * PIXEL_BYTES))
    {
        return failed("made");
    }

    _isStale = false;
    return {};
}

std::expected<void, std::string> TacticalPanel::draw(EditorMap& map)
{
    if (_isStale)
    {
        if (auto painted = paint(map); !painted)
        {
            return painted;
        }
    }

    if (_shown.right <= _shown.left)
    {
        return {};
    }

    const SDL_Rect place{static_cast<int>(_shown.left), static_cast<int>(_shown.top),
                         static_cast<int>(_shown.right - _shown.left), static_cast<int>(_shown.bottom - _shown.top)};
    SDL_FRect to{};
    SDL_RectToFRect(&place, &to);
    const RECT outline = tacticalOutline(_view, _size, _shown);
    // A line is a point wide, inside the map's square.
    const float line = (std::max)(1.0f, std::floor(_scale));
    const auto left = static_cast<float>(outline.left);
    const auto top = static_cast<float>(outline.top);
    const auto width = static_cast<float>(outline.right - outline.left);
    const auto height = static_cast<float>(outline.bottom - outline.top);
    const std::array<SDL_FRect, 4> sides = {{{left, top, width, line},
                                             {left, top + height - line, width, line},
                                             {left, top, line, height},
                                             {left + width - line, top, line, height}}};
    const bool isDrawn =
        SDL_RenderTexture(&_renderer, _texture.get(), nullptr, &to) && SDL_SetRenderClipRect(&_renderer, &place) &&
        SDL_SetRenderDrawColor(&_renderer, GetRValue(TACTICAL_OUTLINE_COLOR), GetGValue(TACTICAL_OUTLINE_COLOR),
                               GetBValue(TACTICAL_OUTLINE_COLOR), SDL_ALPHA_OPAQUE) &&
        SDL_RenderFillRects(&_renderer, sides.data(), static_cast<int>(sides.size())) &&
        SDL_SetRenderClipRect(&_renderer, nullptr);

    if (!isDrawn)
    {
        return failed("drawn");
    }

    return {};
}

std::optional<POINT> TacticalPanel::targetAt(SDL_FPoint point, bool goesOn) const
{
    const POINT at = {static_cast<LONG>(std::lround(point.x)), static_cast<LONG>(std::lround(point.y))};
    const bool isOnMap = at.x >= _shown.left && at.x < _shown.right && at.y >= _shown.top && at.y < _shown.bottom;

    if (_shown.right <= _shown.left || (!isOnMap && !goesOn))
    {
        return std::nullopt;
    }

    return tacticalTarget(at, _view, _size, _shown);
}
