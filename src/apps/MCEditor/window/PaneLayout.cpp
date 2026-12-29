#include "stdafx.h"
#include "window/PaneLayout.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <ranges>
#include <utility>

namespace
{
    /// <summary>The smallest a pane gets, and what the map keeps.</summary>
    constexpr float LEAST_WIDTH = 260.0f;
    constexpr float LEAST_HEIGHT = 90.0f;
    constexpr float LEAST_MAP_WIDTH = LEAST_WIDTH;
    constexpr float LEAST_MAP_HEIGHT = 160.0f;
    /// <summary>The sizes of Windows' panes at first; a side without any takes a pane at most that wide or high.</summary>
    constexpr int32_t COLUMN_WIDTH = 320;
    constexpr int32_t TACTICAL_HEIGHT = 250;
    constexpr int32_t FEATURES_HEIGHT = 560;
    constexpr int32_t PROBLEMS_HEIGHT = 167;
    constexpr int32_t PROBLEMS_WIDTH = 640;
    /// <summary>How near the map's side a pane is dropped to go there, as a part of the map.</summary>
    constexpr float NEAR_SIDE = 0.25f;

    constexpr PaneSide ALL_SIDES[] = {PaneSide::Left, PaneSide::Right, PaneSide::Top, PaneSide::Bottom};
    static_assert(std::size(ALL_SIDES) == PANE_SIDES);

    /// <summary>The smallest a pane of the side gets along it, and across it.</summary>
    constexpr float leastLength(PaneSide side)
    {
        return isColumn(side) ? LEAST_HEIGHT : LEAST_WIDTH;
    }

    constexpr float leastBreadth(PaneSide side)
    {
        return isColumn(side) ? LEAST_WIDTH : LEAST_HEIGHT;
    }

    /// <summary>How much of <paramref name="rect"/> is along the side, and across it.</summary>
    constexpr float lengthOf(PaneSide side, const PaneRect& rect)
    {
        return isColumn(side) ? rect.height : rect.width;
    }

    constexpr float breadthOf(PaneSide side, const PaneRect& rect)
    {
        return isColumn(side) ? rect.width : rect.height;
    }

    int32_t pointsOf(float size)
    {
        return std::clamp(static_cast<int32_t>(std::lround(size)), 1, PaneLayout::LARGEST);
    }

    /// <summary>The room two opposite sides take of <paramref name="all"/>, of which the map keeps its least.</summary>
    std::pair<float, float> breadths(float first, float second, float least, float all, float leastOfMap)
    {
        first = first > 0.0f ? (std::max)(first, least) : 0.0f;
        second = second > 0.0f ? (std::max)(second, least) : 0.0f;
        const float room = (std::max)(0.0f, all - leastOfMap);

        if (const float sum = first + second; sum > room)
        {
            first = std::floor(first * room / sum);
            second = std::floor(second * room / sum);
        }

        return {first, second};
    }
}

std::optional<PaneRect> PaneLayout::Placed::rectOf(std::string_view id) const
{
    const auto found = std::ranges::find(panes, id, &PlacedPane::id);
    return found != panes.end() ? std::optional(found->rect) : std::nullopt;
}

PaneLayout::PaneLayout()
{
    side(PaneSide::Left) = {.breadth = COLUMN_WIDTH, .panes = {}};
    side(PaneSide::Right) = {.breadth = COLUMN_WIDTH,
                             .panes = {{.id = std::string(TACTICAL), .length = TACTICAL_HEIGHT},
                                       {.id = std::string(FEATURES), .length = FEATURES_HEIGHT}}};
    side(PaneSide::Top) = {.breadth = PROBLEMS_HEIGHT, .panes = {}};
    side(PaneSide::Bottom) = {.breadth = PROBLEMS_HEIGHT,
                              .panes = {{.id = std::string(PROBLEMS), .length = PROBLEMS_WIDTH}}};
}

std::optional<PaneLayout> PaneLayout::of(Sides sides)
{
    const auto isSize = [](int32_t size) { return size >= 1 && size <= LARGEST; };
    std::vector<std::string_view> ids;

    for (const Side& side : sides)
    {
        if (!isSize(side.breadth) || !std::ranges::all_of(side.panes, isSize, &Pane::length))
        {
            return std::nullopt;
        }

        std::ranges::copy(side.panes | std::views::transform(&Pane::id), std::back_inserter(ids));
    }

    constexpr std::string_view PANES[] = {TACTICAL, FEATURES, PROBLEMS};
    return std::ranges::is_permutation(ids, PANES) ? std::optional(PaneLayout(std::move(sides))) : std::nullopt;
}

PaneLayout::Placed PaneLayout::placed(const Room& room) const
{
    const auto shownAt = [&](PaneSide at)
    {
        std::vector<Pane> shown;
        std::ranges::copy_if(side(at).panes, std::back_inserter(shown),
                             [&](const Pane& pane) { return std::ranges::contains(room.shown, pane.id); });
        return shown;
    };

    const auto breadthAt = [&](PaneSide at)
    { return shownAt(at).empty() ? 0.0f : static_cast<float>(side(at).breadth); };

    const auto [left, right] =
        breadths(breadthAt(PaneSide::Left), breadthAt(PaneSide::Right), LEAST_WIDTH, room.width, LEAST_MAP_WIDTH);
    const auto [top, bottom] =
        breadths(breadthAt(PaneSide::Top), breadthAt(PaneSide::Bottom), LEAST_HEIGHT, room.height, LEAST_MAP_HEIGHT);
    const float width = (std::max)(0.0f, room.width - left - right);
    Placed placed{.map = {left, top, width, (std::max)(0.0f, room.height - top - bottom)}, .panes = {}, .dividers = {}};
    const std::array<PaneRect, PANE_SIDES> rects = {{{0.0f, 0.0f, left, room.height},
                                                     {room.width - right, 0.0f, right, room.height},
                                                     {left, 0.0f, width, top},
                                                     {left, room.height - bottom, width, bottom}}};
    const auto addDivider = [&placed](PaneSide at, std::string before, const PaneRect& line)
    { placed.dividers.push_back({.divider = {.side = at, .before = std::move(before)}, .line = line}); };

    for (const PaneSide at : ALL_SIDES)
    {
        const std::vector<Pane> shown = shownAt(at);
        const PaneRect& all = rects[static_cast<size_t>(at)];

        if (shown.empty())
        {
            continue;
        }

        // Its edge at the map.
        const float across = at == PaneSide::Left ? all.left + all.width : all.left;
        const float down = at == PaneSide::Top ? all.top + all.height : all.top;
        addDivider(at, {},
                   isColumn(at) ? PaneRect{across, all.top, 0.0f, all.height}
                                : PaneRect{all.left, down, all.width, 0.0f});
        float start = isColumn(at) ? all.top : all.left;
        float rest = lengthOf(at, all);

        for (size_t i = 0; i < shown.size(); i++)
        {
            const auto after = static_cast<float>(shown.size() - 1 - i);
            const float most = rest - after * leastLength(at);
            // The last has the rest; where there isn't the least for each, all have the same.
            const float length = after == 0.0f            ? rest
                                 : most < leastLength(at) ? std::floor(rest / (after + 1.0f))
                                                          : std::clamp(static_cast<float>(shown[i].length),
                                                                       leastLength(at), std::floor(most));
            placed.panes.push_back({.id = shown[i].id,
                                    .rect = isColumn(at) ? PaneRect{all.left, start, all.width, length}
                                                         : PaneRect{start, all.top, length, all.height}});
            start += length;
            rest -= length;

            if (after != 0.0f)
            {
                addDivider(at, shown[i].id,
                           isColumn(at) ? PaneRect{all.left, start, all.width, 0.0f}
                                        : PaneRect{start, all.top, 0.0f, all.height});
            }
        }
    }

    return placed;
}

std::vector<PaneLayout::Pane> PaneLayout::shownOf(PaneSide at, const Placed& placed) const
{
    std::vector<Pane> shown;

    for (const Pane& pane : side(at).panes)
    {
        if (const std::optional<PaneRect> rect = placed.rectOf(pane.id); rect.has_value())
        {
            shown.push_back({.id = pane.id, .length = pointsOf(lengthOf(at, *rect))});
        }
    }

    return shown;
}

void PaneLayout::keepLengths(PaneSide at, const std::vector<Pane>& panes)
{
    for (const Pane& kept : panes)
    {
        std::ranges::find(side(at).panes, kept.id, &Pane::id)->length = kept.length;
    }
}

PaneLayout PaneLayout::resized(const Room& room, const Divider& divider, float by) const
{
    PaneLayout layout = *this;
    const Placed before = placed(room);
    const PaneSide at = divider.side;
    std::vector<Pane> shown = shownOf(at, before);

    if (shown.empty())
    {
        return layout;
    }

    if (divider.before.empty())
    {
        // Towards the map it grows, as far as the map keeps its least.
        const float breadth = breadthOf(at, *before.rectOf(shown.front().id));
        const float grown = at == PaneSide::Left || at == PaneSide::Top ? by : -by;
        const float free = isColumn(at) ? before.map.width - LEAST_MAP_WIDTH : before.map.height - LEAST_MAP_HEIGHT;
        const float most = (std::max)(leastBreadth(at), breadth + (std::max)(0.0f, free));
        layout.side(at).breadth = pointsOf(std::clamp(breadth + grown, leastBreadth(at), most));
        return layout;
    }

    const auto first = std::ranges::find(shown, divider.before, &Pane::id);

    if (first == shown.end() || std::next(first) == shown.end())
    {
        return layout;
    }

    Pane& next = *std::next(first);
    const int32_t both = first->length + next.length;
    const auto least = (std::min)(static_cast<int32_t>(leastLength(at)), both / 2);
    first->length = std::clamp(first->length + static_cast<int32_t>(std::lround(by)), least, both - least);
    next.length = both - first->length;
    layout.keepLengths(at, shown);
    return layout;
}

std::optional<PaneLayout::Spot> PaneLayout::spotAt(const Room& room, std::string_view id, float x, float y) const
{
    const Placed now = placed(room);
    // The others of a side whose middle is before the point: the pane goes after them, and after what's hidden there.
    const auto spotIn = [&](PaneSide at)
    {
        std::vector<Pane> others = side(at).panes;
        std::erase_if(others, [id](const Pane& pane) { return pane.id == id; });
        Spot spot{.side = at, .index = 0};

        for (size_t i = 0; i < others.size(); i++)
        {
            const std::optional<PaneRect> rect = now.rectOf(others[i].id);

            if (rect.has_value() &&
                (isColumn(at) ? y >= rect->top + rect->height / 2.0f : x >= rect->left + rect->width / 2.0f))
            {
                spot.index = i + 1;
            }
        }

        return spot;
    };

    for (const PaneSide at : ALL_SIDES)
    {
        for (const Pane& pane : side(at).panes)
        {
            if (const std::optional<PaneRect> rect = now.rectOf(pane.id); rect.has_value() && rect->contains(x, y))
            {
                return pane.id == id ? std::nullopt : std::optional(spotIn(at));
            }
        }
    }

    if (!now.map.contains(x, y))
    {
        return std::nullopt;
    }

    // The side it's nearest to, of the map.
    const float across = (x - now.map.left) / now.map.width;
    const float down = (y - now.map.top) / now.map.height;
    const std::array<float, PANE_SIDES> distances = {across, 1.0f - across, down, 1.0f - down};
    const auto nearest = std::ranges::min_element(distances);
    return *nearest <= NEAR_SIDE ? std::optional(spotIn(ALL_SIDES[nearest - distances.begin()])) : std::nullopt;
}

PaneLayout PaneLayout::moved(const Room& room, std::string_view id, const Spot& spot) const
{
    const std::optional<PaneRect> size = placed(room).rectOf(id);
    PaneLayout layout = *this;

    if (!size.has_value())
    {
        return layout;
    }

    for (Side& from : layout._sides)
    {
        std::erase_if(from.panes, [id](const Pane& pane) { return pane.id == id; });
    }

    // The others there as they are without it: it takes its room from the larger one beside it.
    std::vector<Pane> others = layout.shownOf(spot.side, layout.placed(room));
    Side& to = layout.side(spot.side);
    Pane pane{.id = std::string(id), .length = pointsOf(lengthOf(spot.side, *size))};

    if (others.empty())
    {
        const int32_t most = isColumn(spot.side) ? COLUMN_WIDTH : TACTICAL_HEIGHT;
        to.breadth = (std::min)(pointsOf(breadthOf(spot.side, *size)), most);
    }
    else
    {
        const auto isBefore = [&](const Pane& other)
        {
            return std::ranges::find(to.panes, other.id, &Pane::id) - to.panes.begin() <
                   static_cast<ptrdiff_t>(spot.index);
        };

        const auto after = std::ranges::partition_point(others, isBefore);
        const auto larger = after == others.begin()                                              ? after
                            : after == others.end() || std::prev(after)->length >= after->length ? std::prev(after)
                                                                                                 : after;
        pane.length = (std::min)(pane.length, larger->length / 2);
        larger->length -= pane.length;
        layout.keepLengths(spot.side, others);
    }

    to.panes.insert(to.panes.begin() + static_cast<ptrdiff_t>((std::min)(spot.index, to.panes.size())), pane);
    return layout;
}
