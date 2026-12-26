#include "stdafx.h"
#include "window/WindowBox.h"
#include "Thumbnail.h"

namespace
{
    constexpr int32_t PIXEL_BYTES = 4;
}

std::optional<size_t> pickedByKey(SDL_Keycode key, const std::optional<size_t>& picked, size_t count)
{
    if (count == 0 || (key != SDLK_UP && key != SDLK_DOWN))
    {
        return std::nullopt;
    }

    if (!picked.has_value())
    {
        return key == SDLK_DOWN ? 0 : count - 1;
    }

    return key == SDLK_DOWN ? (std::min)(*picked + 1, count - 1) : *picked - (*picked > 0 ? 1 : 0);
}

WindowUi::Picture pictureOfThumbnail(const Thumbnail& thumbnail)
{
    WindowUi::Picture picture{.width = static_cast<int32_t>(thumbnail.size().cx),
                              .height = static_cast<int32_t>(thumbnail.size().cy),
                              .isSmooth = true};
    picture.pixels.reserve(thumbnail.pixels().size() * PIXEL_BYTES);

    for (const uint32_t pixel : thumbnail.pixels())
    {
        picture.pixels.insert(picture.pixels.end(),
                              {static_cast<uint8_t>(pixel >> 16), static_cast<uint8_t>(pixel >> 8),
                               static_cast<uint8_t>(pixel), static_cast<uint8_t>(pixel >> 24)});
    }

    return picture;
}
