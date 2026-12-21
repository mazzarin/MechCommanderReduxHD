#include "stdafx.h"
#include "platform/MCChangedBoxes.h"

namespace
{
    int64_t Area(const SDL_Rect& rect)
    {
        return static_cast<int64_t>(rect.w) * static_cast<int64_t>(rect.h);
    }

    SDL_Rect Union(const SDL_Rect& first, const SDL_Rect& second)
    {
        SDL_Rect both{};
        SDL_GetRectUnion(&first, &second, &both);
        return both;
    }
}

void MCAddChangedBox(std::vector<SDL_Rect>& boxes, SDL_Rect box)
{
    if (box.w <= 0 || box.h <= 0)
    {
        return;
    }

    for (auto overlapping = boxes.begin(); overlapping != boxes.end();)
    {
        if (SDL_HasRectIntersection(&box, &*overlapping))
        {
            box = Union(box, *overlapping);
            boxes.erase(overlapping);
            overlapping = boxes.begin();
        }
        else
        {
            ++overlapping;
        }
    }

    if (boxes.size() < MCMostChangedBoxes)
    {
        boxes.push_back(box);
        return;
    }

    const auto added = [&box](const SDL_Rect& other) { return Area(Union(box, other)) - Area(box) - Area(other); };
    const auto nearest = std::ranges::min_element(boxes, {}, added);
    const SDL_Rect joined = Union(box, *nearest);
    boxes.erase(nearest);
    MCAddChangedBox(boxes, joined);
}
