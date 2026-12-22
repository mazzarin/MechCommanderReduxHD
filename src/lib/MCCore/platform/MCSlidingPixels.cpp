#include "stdafx.h"
#include "platform/MCSlidingPixels.h"

#include "platform/MCRenderer.h"

namespace
{
    /// <summary>
    /// Room kept while it is at least this share of the picture's size (a quarter): a zoom easing out, larger each frame,
    /// makes new pixels only when it has used most of the last ones' room.
    /// </summary>
    constexpr size_t LeastRoomShareOf = 4;

    /// <summary>Moves the window's first pixel to <paramref name="before"/> bytes into its memory.</summary>
    void Place(MCWindow& window, size_t before)
    {
        const size_t room = window.Room.Before + window.Room.After;
        uint8_t* const memory = window.Pixels.get() - window.Room.Before;
        window.Pixels = std::shared_ptr<uint8_t[]>(window.Pixels, memory + before);
        window.Room = MCWindow::MCRoom{.Before = before, .After = room - before};
    }
}

auto MCSlidingPixels::Make(MCWindow& window, int32_t width, int32_t height, bool withRoom) -> void
{
    if (window.Pixels != nullptr)
    {
        // (Draws held onto them are for the size they have.)
        MCRenderer::BeforeRead(window.Bytes());
    }

    const size_t held = window.Pixels != nullptr ? window.Room.Before + window.Size() + window.Room.After : 0;
    window.XMax = width - 1;
    window.YMax = height - 1;
    const size_t size = window.Size();

    if (window.Pixels == nullptr || held < size + (withRoom ? size / LeastRoomShareOf : 0))
    {
        // Not zeroed whole: the room's memory isn't touched until a move reaches it.
        const size_t room = withRoom ? size : 0;
        window.Pixels = std::shared_ptr<uint8_t[]>(new uint8_t[size + room]);
        window.Room = MCWindow::MCRoom{.Before = 0, .After = room};
    }
    else
    {
        window.Pixels = std::shared_ptr<uint8_t[]>(window.Pixels, window.Pixels.get() - window.Room.Before);
        window.Room = MCWindow::MCRoom{.Before = 0, .After = held - size};
    }

    Centre(window);
    std::ranges::fill(window.Bytes(), uint8_t{0});
}

auto MCSlidingPixels::Move(MCWindow& window, int32_t dx, int32_t dy) -> bool
{
    // How much earlier the moved picture starts (later when negative).
    const int64_t earlier = static_cast<int64_t>(dy) * (window.XMax + 1) + dx;
    const auto distance = static_cast<size_t>(std::abs(earlier));

    if (earlier >= 0 ? distance <= window.Room.Before : distance <= window.Room.After)
    {
        Place(window, earlier >= 0 ? window.Room.Before - distance : window.Room.Before + distance);
        return true;
    }

    const size_t size = window.Size();
    const uint8_t* const was = window.Pixels.get();
    Centre(window);

    if (distance < size)
    {
        std::memmove(window.Pixels.get() + (earlier > 0 ? distance : 0), was + (earlier > 0 ? 0 : distance),
                     size - distance);
    }

    return false;
}

auto MCSlidingPixels::Centre(MCWindow& window) -> void
{
    Place(window, (window.Room.Before + window.Room.After) / 2);
}
