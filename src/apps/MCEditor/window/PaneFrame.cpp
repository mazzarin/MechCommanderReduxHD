#include "stdafx.h"
#include "window/PaneFrame.h"

#include <RmlUi/Core/Context.h>

#include <cmath>
#include <format>

namespace
{
    // The elements of editor.rml, and the edges made here.
    constexpr char ROOM[] = "middle";
    constexpr char MAP[] = "map";
    constexpr char DIVIDERS[] = "dividers";
    constexpr char MARK[] = "pane-mark";
    constexpr char HIDDEN[] = "hidden";
    constexpr char DIVIDER_CLASS[] = ".divider";
    constexpr char CAPTION_CLASS[] = ".caption";

    constexpr std::string_view PANES[] = {PaneLayout::TACTICAL, PaneLayout::FEATURES, PaneLayout::PROBLEMS};

    /// <summary>How wide an edge is to take, and where in it its line is, in points: editor.rcss has the same.</summary>
    constexpr float DIVIDER_WIDTH = 7.0f;
    constexpr float DIVIDER_LINE = 3.0f;
    /// <summary>How far a caption is dragged before the pane goes with it, in points.</summary>
    constexpr float LEAST_DRAG = 4.0f;

    /// <summary>The element of an edge.</summary>
    std::string idOf(const PaneLayout::Divider& divider)
    {
        return divider.before.empty() ? std::format("divider-{}", static_cast<int32_t>(divider.side))
                                      : std::format("divider-{}", divider.before);
    }

    void place(Rml::Element& element, const PaneRect& rect)
    {
        const auto put = [&element](const char* property, float points)
        { element.SetProperty(property, std::format("{:.2f}dp", points)); };
        put("left", rect.left);
        put("top", rect.top);
        put("width", rect.width);
        put("height", rect.height);
    }
}

PaneFrame::PaneFrame(Rml::ElementDocument& document, PaneLayout layout)
    : _document(document)
    , _layout(std::move(layout))
    , _acrossPointer(SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE))
    , _downPointer(SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NS_RESIZE))
{
    std::string rml;
    const auto add = [&rml](const PaneLayout::Divider& divider)
    { rml += std::format("<div id=\"{}\" class=\"divider hidden\"><div></div></div>", idOf(divider)); };

    for (size_t side = 0; side < PANE_SIDES; side++)
    {
        add({.side = static_cast<PaneSide>(side), .before = {}});
    }

    for (const std::string_view pane : PANES)
    {
        add({.side = {}, .before = std::string(pane)});
    }

    find(DIVIDERS).SetInnerRML(rml);
}

float PaneFrame::scale() const
{
    return _document.GetContext()->GetDensityIndependentPixelRatio();
}

PaneLayout::Room PaneFrame::room() const
{
    const Rml::Vector2f size = find(ROOM).GetBox().GetSize(Rml::BoxArea::Content) / scale();
    PaneLayout::Room room{.width = size.x, .height = size.y, .shown = {}};

    for (const std::string_view pane : PANES)
    {
        if (std::string id(pane); !find(id).IsClassSet(HIDDEN))
        {
            room.shown.push_back(std::move(id));
        }
    }

    return room;
}

bool PaneFrame::update()
{
    PaneLayout::Placed placed = _layout.placed(room());

    if (placed == _shown)
    {
        return false;
    }

    place(find(MAP), placed.map);

    for (const PaneLayout::PlacedPane& pane : placed.panes)
    {
        place(find(pane.id), pane.rect);
    }

    Rml::Element& dividers = find(DIVIDERS);

    for (int i = 0; i < dividers.GetNumChildren(); i++)
    {
        dividers.GetChild(i)->SetClass(HIDDEN, true);
    }

    for (const auto& [divider, line] : placed.dividers)
    {
        const bool isAcross = divider.isMovedAcross();
        Rml::Element& element = find(idOf(divider));
        element.SetClass(HIDDEN, false);
        element.SetClass("across", isAcross);
        place(element, isAcross ? PaneRect{line.left - DIVIDER_LINE, line.top, DIVIDER_WIDTH, line.height}
                                : PaneRect{line.left, line.top - DIVIDER_LINE, line.width, DIVIDER_WIDTH});
    }

    _shown = std::move(placed);
    return true;
}

std::optional<PaneLayout::Divider> PaneFrame::dividerOf(const Rml::Element* element) const
{
    const Rml::Element* edge = element != nullptr ? element->Closest(DIVIDER_CLASS) : nullptr;

    if (edge == nullptr || !_shown.has_value())
    {
        return std::nullopt;
    }

    const auto found = std::ranges::find(_shown->dividers, edge->GetId(),
                                         [](const PaneLayout::PlacedDivider& placed) { return idOf(placed.divider); });
    return found != _shown->dividers.end() ? std::optional(found->divider) : std::nullopt;
}

bool PaneFrame::press(const Rml::Element* hovered, SDL_FPoint pointer)
{
    if (std::optional<PaneLayout::Divider> divider = dividerOf(hovered); divider.has_value())
    {
        _held = Held{.divider = std::move(divider), .pane = {}, .start = pointer, .before = _layout};
        return true;
    }

    const Rml::Element* caption = hovered != nullptr ? hovered->Closest(CAPTION_CLASS) : nullptr;

    // Its button is its own.
    if (caption == nullptr || hovered->Closest("button") != nullptr)
    {
        return false;
    }

    const std::string pane = caption->GetParentNode()->GetId();

    if (std::ranges::contains(PANES, pane))
    {
        _held = Held{.divider = {}, .pane = pane, .start = pointer, .before = _layout};
    }

    return _held.has_value();
}

void PaneFrame::drag(SDL_FPoint pointer)
{
    const float across = (pointer.x - _held->start.x) / scale();
    const float down = (pointer.y - _held->start.y) / scale();
    const PaneLayout::Room room = this->room();

    if (_held->divider.has_value())
    {
        _layout = _held->before.resized(room, *_held->divider, _held->divider->isMovedAcross() ? across : down);
        return;
    }

    _held->isMoving = _held->isMoving || std::hypot(across, down) >= LEAST_DRAG;

    if (_held->isMoving)
    {
        const Rml::Vector2f corner = find(ROOM).GetAbsoluteOffset(Rml::BoxArea::Content);
        mark(room, {(pointer.x - corner.x) / scale(), (pointer.y - corner.y) / scale()});
    }
}

void PaneFrame::mark(const PaneLayout::Room& room, SDL_FPoint point)
{
    const std::optional<PaneLayout::Spot> spot = _layout.spotAt(room, _held->pane, point.x, point.y);
    _next = spot.has_value() ? std::optional(_layout.moved(room, _held->pane, *spot)) : std::nullopt;
    Rml::Element& mark = find(MARK);
    mark.SetClass(HIDDEN, !_next.has_value());

    if (_next.has_value())
    {
        place(mark, _next->placed(room).rectOf(_held->pane).value_or(PaneRect()));
    }
}

void PaneFrame::release()
{
    _layout = _next.value_or(_layout);
    letGo();
}

void PaneFrame::giveUp()
{
    _layout = _held->before;
    letGo();
}

void PaneFrame::letGo()
{
    _held.reset();
    _next.reset();
    find(MARK).SetClass(HIDDEN, true);
}

void PaneFrame::showPointer(const Rml::Element* hovered)
{
    const std::optional<PaneLayout::Divider> divider = isHeld() ? _held->divider : dividerOf(hovered);
    SDL_Cursor* const pointer = !divider.has_value()       ? nullptr
                                : divider->isMovedAcross() ? _acrossPointer.get()
                                                           : _downPointer.get();

    if (std::exchange(_pointer, pointer) != pointer)
    {
        SDL_SetCursor(pointer != nullptr ? pointer : SDL_GetDefaultCursor());
    }
}
