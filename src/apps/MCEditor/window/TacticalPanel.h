#pragma once

#include "window/WindowSdl.h"

#include "HdTacticalMap.h"
#include "platform/MCSdlHandle.h"

class EditorMap;

// Port-only (Redux HD): the tactical map in the editor's window on the systems without MFC, as TacticalMapPane is Windows':
// the whole map in small, with the part the view shows outlined. It's as the game shows it in Redux HD, drawn again a moment
// after each change; 1998's until the first such drawing.

class TacticalPanel
{
public:
    explicit TacticalPanel(SDL_Renderer& renderer) : _renderer(renderer) {}

    /// <summary>Where the pane's inside is in the window's pixels, and how many of them a point is.</summary>
    void setPlace(const SDL_Rect& place, float scale);
    /// <summary>The map changed, or is another: it's drawn again.</summary>
    void refresh();
    /// <summary>The map is about to be replaced: what was drawn of it goes.</summary>
    void drop();
    /// <summary>
    /// To call as the window waits, while the pane shows: takes the HD map drawn, and has it drawn again when the map of
    /// <paramref name="document"/> has been still for a moment at <paramref name="now"/>, in milliseconds. Not in the
    /// middle of a drag.
    /// </summary>
    void tick(MapDocument& document, uint64_t now, bool isDragging);
    /// <summary>Whether it's the HD map of the map as it is.</summary>
    bool isHd() const { return _hd.isDrawn() && !_hd.isStale() && !_hd.isBusy(); }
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
    /// <summary>The map as 1998's tactical map draws it.</summary>
    HdMap classicMap(EditorMap& map) const;

    SDL_Renderer& _renderer;
    RECT _area = {};
    /// <summary>The map's own size, and where it shows.</summary>
    SIZE _size = {};
    RECT _shown = {};
    RECT _view = {};
    float _scale = 1.0f;
    MCSdlHandle<SDL_Texture> _texture;
    bool _isStale = true;
    HdTacticalMap _hd;
    /// <summary>When the next HD drawing starts; none before the wait for it has begun.</summary>
    std::optional<uint64_t> _hdAt;
};
