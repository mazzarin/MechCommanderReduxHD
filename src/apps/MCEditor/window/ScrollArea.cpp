#include "stdafx.h"
#include "window/ScrollArea.h"

#include <format>

namespace
{
    /// <summary>Things made beyond the area's edges, in points, so that a small scroll makes none.</summary>
    constexpr float BEYOND = 80.0f;
}

void ScrollArea::attach(Rml::Element& element, std::string act, Maker maker)
{
    _element = &element;
    _act = std::move(act);
    _maker = std::move(maker);
    _element->SetInnerRML("<div class=\"content\"></div>");
    _content = _element->GetFirstChild();
}

float ScrollArea::scale() const
{
    return _element->GetContext()->GetDensityIndependentPixelRatio();
}

float ScrollArea::width() const
{
    return _element->GetClientWidth() / scale();
}

float ScrollArea::height() const
{
    return _element->GetClientHeight() / scale();
}

void ScrollArea::setPlaces(std::vector<ScrollPlace> places, float height)
{
    _places = std::move(places);
    _shown.clear();
    _content->SetInnerRML("");
    _content->SetProperty("height", std::format("{}dp", height));
    _isStale = true;
}

void ScrollArea::setLines(size_t count, float height)
{
    std::vector<ScrollPlace> places;
    places.reserve(count);

    for (size_t i = 0; i < count; i++)
    {
        places.push_back({.top = static_cast<float>(i) * height, .height = height});
    }

    setPlaces(std::move(places), static_cast<float>(count) * height);
}

std::pair<size_t, size_t> ScrollArea::inView() const
{
    const float top = _element->GetScrollTop() / scale() - BEYOND;
    const float bottom = top + _element->GetClientHeight() / scale() + BEYOND * 2.0f;
    // The places go down, so those in view are together: a row's are all as high.
    const auto first =
        std::ranges::find_if(_places, [&](const ScrollPlace& place) { return place.top + place.height > top; });
    const auto last = std::find_if(first, _places.end(), [&](const ScrollPlace& place) { return place.top >= bottom; });
    return {static_cast<size_t>(first - _places.begin()), static_cast<size_t>(last - _places.begin())};
}

void ScrollArea::refresh()
{
    _isStale = true;
}

void ScrollArea::update()
{
    if (_element == nullptr)
    {
        return;
    }

    const auto [first, last] = inView();
    const bool isSame = _shown.size() == last - first && (_shown.empty() || _shown.front().index == first);

    if (_isStale || !isSame)
    {
        make(first, last);
        _isStale = false;
    }
}

void ScrollArea::make(size_t first, size_t last)
{
    // Those that stay keep their elements, so that a second click on one is still a double click.
    const auto isGone = [&](const Shown& shown) { return shown.index < first || shown.index >= last; };

    for (size_t i = _shown.size(); i-- > 0;)
    {
        if (isGone(_shown[i]))
        {
            _content->RemoveChild(_content->GetChild(static_cast<int>(i)));
            _shown.erase(_shown.begin() + static_cast<ptrdiff_t>(i));
        }
    }

    for (size_t index = first; index < last; index++)
    {
        const size_t at = index - first;
        ScrollThing thing = _maker(index);

        if (at >= _shown.size() || _shown[at].index != index)
        {
            const ScrollPlace& place = _places[index];
            Rml::ElementPtr made = _element->GetOwnerDocument()->CreateElement("div");
            made->SetAttribute("act", _act);
            made->SetAttribute("value", std::to_string(index));
            made->SetProperty("position", "absolute");
            made->SetProperty("left", std::format("{}dp", place.left));
            made->SetProperty("top", std::format("{}dp", place.top));
            made->SetProperty("width", place.width > 0.0f ? std::format("{}dp", place.width) : "100%");
            made->SetProperty("height", std::format("{}dp", place.height));
            Rml::Element* before = _content->GetChild(static_cast<int>(at));
            before != nullptr ? _content->InsertBefore(std::move(made), before)
                              : _content->AppendChild(std::move(made));
            _shown.insert(_shown.begin() + static_cast<ptrdiff_t>(at), {.index = index});
        }

        Rml::Element& element = *_content->GetChild(static_cast<int>(at));
        ScrollThing& shown = _shown[at].thing;

        if (thing.classes != shown.classes)
        {
            element.SetClassNames(thing.classes);
        }

        if (thing.rml != shown.rml)
        {
            element.SetInnerRML(thing.rml);
        }

        if (thing.title != shown.title)
        {
            element.SetAttribute("title", thing.title);
        }

        shown = std::move(thing);
    }
}

void ScrollArea::scrollToTop()
{
    _element->SetScrollTop(0.0f);
    _isStale = true;
}

void ScrollArea::show(size_t index)
{
    const ScrollPlace& place = _places[index];
    const float top = _element->GetScrollTop() / scale();
    // What the area keeps free above its first thing and under its last, which stays round this one too.
    const Rml::Box& box = _element->GetBox();
    const float above = box.GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Top) / scale();
    const float under = box.GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Bottom) / scale();
    const float bottom = above + place.top + place.height + under;
    const float shown = height();

    if (place.top < top)
    {
        _element->SetScrollTop(place.top * scale());
    }
    else if (bottom > top + shown)
    {
        _element->SetScrollTop((bottom - shown) * scale());
    }
}

Rml::Element* ScrollArea::elementOf(size_t index) const
{
    const auto shown = std::ranges::find(_shown, index, &Shown::index);
    return shown != _shown.end() ? _content->GetChild(static_cast<int>(shown - _shown.begin())) : nullptr;
}
