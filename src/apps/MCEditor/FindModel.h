#pragma once

#include "MapFind.h"

#include <functional>
#include <optional>

class MapDocument;
class MapView;

/// <summary>
/// The Find bar without its window: looks on a view's map for what's typed, and moves the view to the piece shown. The
/// editor's bar is <see cref="FindBar"/>'s with MFC and window/FindPanel.h's elsewhere.
/// </summary>
/// <remarks>Port-only (Redux HD). After each call but <see cref="update"/> the view and the bar are to be drawn again.</remarks>
class FindModel
{
public:
    /// <summary>Looks on <paramref name="view"/>, which shows <paramref name="document"/>, until <see cref="close"/>.</summary>
    void open(MapView& view, MapDocument& document);
    void close();
    bool isOpen() const { return _place.has_value(); }
    /// <summary>
    /// Looks for <paramref name="typed"/> and shows the piece nearest the view's middle. The one shown stays while it still
    /// matches, and the view where it is.
    /// </summary>
    void look(CString typed);
    /// <summary>Shows the piece <paramref name="delta"/> places on.</summary>
    void step(int32_t delta);
    /// <summary>Looks through the map again if it or the text changed.</summary>
    /// <returns>Whether it did: the count may be another.</returns>
    bool update();
    /// <summary>
    /// Marks the pieces found in <paramref name="dc"/>, <paramref name="size"/> large, whose top-left corner shows view
    /// position <paramref name="origin"/>, at zoom level <paramref name="zoom"/>.
    /// </summary>
    void drawMarks(const POINT& origin, HDC dc, const SIZE& size, int32_t zoom) const;
    /// <summary>Adds to <paramref name="state"/> what <see cref="drawMarks"/> would mark now.</summary>
    void addMarks(DrawnState& state) const;
    /// <summary>"4 of 10", "No matches", or empty with nothing typed.</summary>
    CString countText() const { return _find.countText(); }
    bool hasFound() const { return _find.shown() != nullptr; }

private:
    struct Place
    {
        std::reference_wrapper<MapView> view;
        std::reference_wrapper<MapDocument> document;
    };

    /// <summary>Centres the view on the piece shown.</summary>
    void showFound() const;

    std::optional<Place> _place;
    MapFind _find;
};
