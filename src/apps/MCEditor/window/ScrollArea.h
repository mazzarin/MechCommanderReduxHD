#pragma once

#include "window/WindowUi.h"

// Port-only (Redux HD): a scrolled part of the editor's window with many things in it, a list's lines or the library's
// pictures, of which only those in view are made: a search can find thousands.

/// <summary>Where a thing is in the area, in points.</summary>
struct ScrollPlace
{
    float left = 0.0f;
    float top = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

/// <summary>A thing as it shows: its style classes and what's in it.</summary>
struct ScrollThing
{
    std::string classes;
    std::string rml;
    /// <summary>What says more of it as the pointer rests on it.</summary>
    std::string title;
};

class ScrollArea
{
public:
    using Maker = std::function<ScrollThing(size_t index)>;

    /// <summary>
    /// Fills <paramref name="element"/>, which scrolls, from now on. An event of a thing is <paramref name="act"/>'s, its
    /// value the thing's place in the list.
    /// </summary>
    void attach(Rml::Element& element, std::string act, Maker maker);
    /// <summary>The things' places, in order from the top, and how far down they go.</summary>
    void setPlaces(std::vector<ScrollPlace> places, float height);
    /// <summary>Lines <paramref name="height"/> high, one under the other over the whole width.</summary>
    void setLines(size_t count, float height);
    /// <summary>Makes those in view again where they show something else now.</summary>
    void refresh();
    /// <summary>To call before each drawing: makes those that a scroll has brought in view.</summary>
    void update();
    void scrollToTop();
    /// <summary>Scrolls so that thing <paramref name="index"/> is in view.</summary>
    void show(size_t index);
    size_t count() const { return _places.size(); }
    /// <summary>The first thing in view, and the one after the last.</summary>
    std::pair<size_t, size_t> inView() const;
    /// <summary>The width there is for things, in points, and the height of what shows.</summary>
    float width() const;
    float height() const;
    const ScrollPlace& place(size_t index) const { return _places[index]; }
    /// <summary>The element of thing <paramref name="index"/>; none when it isn't in view.</summary>
    Rml::Element* elementOf(size_t index) const;

private:
    struct Shown
    {
        size_t index = 0;
        ScrollThing thing;
    };

    float scale() const;
    void make(size_t first, size_t last);

    Rml::Element* _element = nullptr;
    Rml::Element* _content = nullptr;
    std::string _act;
    Maker _maker;
    std::vector<ScrollPlace> _places;
    std::vector<Shown> _shown;
    bool _isStale = true;
};
