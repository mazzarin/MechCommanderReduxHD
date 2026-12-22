#include "stdafx.h"
#include "platform/MCSlidingPixels.h"

#include "platform/MCDrawReach.h"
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

    /// <summary>
    /// Makes the window <paramref name="width"/> x <paramref name="height"/>, in the middle of the memory it has when that
    /// holds as many pixels and enough room, else of new; no pixel is written.
    /// </summary>
    void Fit(MCWindow& window, int32_t width, int32_t height, bool withRoom)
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

        MCSlidingPixels::Centre(window);
    }
}

auto MCSlidingPixels::Make(MCWindow& window, int32_t width, int32_t height, bool withRoom) -> void
{
    Fit(window, width, height, withRoom);
    std::ranges::fill(window.Bytes(), uint8_t{0});
}

auto MCSlidingPixels::Resize(MCWindow& window, int32_t width, int32_t height, int32_t dx, int32_t dy) -> void
{
    SDL_assert(window.Pixels != nullptr);
    const std::shared_ptr<uint8_t[]> was = window.Pixels;
    const auto lengthThen = static_cast<size_t>(window.XMax + 1);
    // Where in the new size the picture stays.
    const MCRect kept =
        MCCommonBox(MCRect{dx, dy, dx + window.XMax, dy + window.YMax}, MCRect{0, 0, width - 1, height - 1});
    Fit(window, width, height, true);

    if (MCIsEmpty(kept))
    {
        std::ranges::fill(window.Bytes(), uint8_t{0});
        return;
    }

    const auto length = static_cast<size_t>(width);
    const auto run = static_cast<size_t>(kept.X1 - kept.X0 + 1);
    const auto rowOf = [&window, length](int32_t y) { return window.Pixels.get() + static_cast<size_t>(y) * length; };
    const auto from = [&](int32_t y)
    { return was.get() + static_cast<size_t>(y - dy) * lengthThen + static_cast<size_t>(kept.X0 - dx); };
    const auto to = [&](int32_t y) { return rowOf(y) + kept.X0; };

    // In the same memory the rows that go further on are moved from the last up, those that go back from the first down,
    // so that none is written over before it's moved: the one kind lies before the other in the memory, both as they were
    // and as they are now. (In new memory either way does.)
    for (int32_t y = kept.Y1; y >= kept.Y0; --y)
    {
        if (std::greater<>()(to(y), from(y)))
        {
            std::memmove(to(y), from(y), run);
        }
    }

    for (int32_t y = kept.Y0; y <= kept.Y1; ++y)
    {
        if (std::less<>()(to(y), from(y)))
        {
            std::memmove(to(y), from(y), run);
        }
    }

    // What the picture doesn't reach.
    std::fill(rowOf(0), rowOf(kept.Y0), uint8_t{0});
    std::fill(rowOf(kept.Y1 + 1), rowOf(height), uint8_t{0});

    for (int32_t y = kept.Y0; y <= kept.Y1; ++y)
    {
        std::fill(rowOf(y), to(y), uint8_t{0});
        std::fill(to(y) + run, rowOf(y) + length, uint8_t{0});
    }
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
