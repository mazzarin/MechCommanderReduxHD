#pragma once

#include "window/WindowSdl.h"

#include "platform/MCSdlHandle.h"

class EditorMap;

// Port-only (Redux HD): the tactical map in the editor's window on the systems without MFC: the whole map in small, with
// the part the view shows outlined.

class TacticalPanel
{
public:
    explicit TacticalPanel(SDL_Renderer& renderer) : _renderer(renderer) {}

    /// <summary>Where the pane's inside is in the window's pixels, and how many of them a point is.</summary>
    void setPlace(const SDL_Rect& place, float scale);
    /// <summary>The map changed, or is another: it's drawn again.</summary>
    void refresh() { _isStale = true; }
    /// <summary>What part of the map the view shows, as the view tells it (MapView::showOnTactical).</summary>
    void setView(const RECT& view);
    std::expected<void, std::string> draw(EditorMap& map);
    /// <summary>
    /// The tactical map's point the view goes to by a click at <paramref name="point"/> of the window; none beside the
    /// map, unless a drag that began on it <paramref name="goesOn"/>.
    /// </summary>
    std::optional<POINT> targetAt(SDL_FPoint point, bool goesOn) const;

private:
    std::expected<void, std::string> paint(EditorMap& map);

    SDL_Renderer& _renderer;
    RECT _area = {};
    /// <summary>The map's own size, and where it shows.</summary>
    SIZE _size = {};
    RECT _shown = {};
    RECT _view = {};
    float _scale = 1.0f;
    MCSdlHandle<SDL_Texture> _texture;
    bool _isStale = true;
};
