#pragma once

#include "FindModel.h"
#include "window/WindowUi.h"

class MapPanel;

// Port-only (Redux HD): Find in the editor's window on the systems without MFC: the bar over the map's top right corner
// (FindModel, in the element "find" of editor.rml).

class FindPanel
{
public:
    /// <summary>The bar in <paramref name="document"/>, which outlives it.</summary>
    explicit FindPanel(Rml::ElementDocument& document) : _document(document) {}

    /// <summary>
    /// Opens the bar over <paramref name="map"/> with the text it had, selected; one that's open only gets the keys.
    /// </summary>
    void open(MapPanel& map, MapDocument& document);
    /// <summary>Closes it if it's open, and its marks go.</summary>
    void close();
    /// <summary>Whether what is typed goes to it.</summary>
    bool isFocused() const;
    /// <summary>Takes an event of the bar.</summary>
    /// <returns>Whether it was one.</returns>
    bool act(const UiAct& act);
    /// <summary>
    /// Takes a key of the box: Enter and Shift+Enter, the arrows up and down, Escape, and Tab, which goes back to the map.
    /// </summary>
    bool key(SDL_Keycode key, bool withShift);
    /// <summary>Marks the pieces found on the map as it's drawn.</summary>
    void drawMarks(const POINT& origin, HDC dc, const SIZE& size, int32_t zoom) const;
    /// <summary>Adds to <paramref name="state"/> what's marked now, looked for again first if the map changed.</summary>
    void addMarks(DrawnState& state);
    /// <summary>To call before each drawing: shows what changed.</summary>
    void update();

private:
    Rml::Element& find(const char* id) const;
    void step(int32_t delta);
    void redraw() const;

    Rml::ElementDocument& _document;
    FindModel _model;
    MCOptionalRef<MapPanel> _map;
};
