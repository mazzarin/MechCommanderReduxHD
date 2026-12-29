#pragma once

#include <SDL3/SDL_rect.h>

#include <span>
#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// Port-only: how the first start's window (MCFirstStart.h) looks: the plain one, SDL's own letters in amber on near
/// black (MCFirstStart.cpp), or the painted one (MCFirstStartPainting.h). What the window asks and shows, its keys and
/// its mouse are the same in both.
/// </summary>
class MCFirstStartLook
{
public:
    /// <summary>The progress as the window shows it.</summary>
    struct MCProgressShown
    {
        std::string_view Heading;
        /// <summary>How much is in, or what's going on.</summary>
        std::string Amount;
        /// <summary>The line under the bar (empty: none).</summary>
        std::string Under;
        /// <summary>The bar's filled part, as shares of its width: where it starts and how long it is.</summary>
        float From = 0;
        float Share = 0;
    };

    virtual ~MCFirstStartLook() = default;

    /// <summary>
    /// Lays a question out, <paramref name="text"/> of at most <paramref name="mostLines"/> lines where the look counts
    /// them, over its <paramref name="buttons"/>, and makes the window its size.
    /// </summary>
    virtual void Ask(std::string_view text, std::span<const std::string_view> buttons, size_t mostLines) = 0;
    /// <summary>Draws the question laid out, under <paramref name="heading"/>, its button <paramref name="lit"/> lit.</summary>
    virtual void DrawQuestion(std::string_view heading, size_t lit) = 0;
    /// <summary>The question's buttons as last laid out, in the window's points, as the mouse gives them.</summary>
    virtual std::vector<SDL_FRect> Buttons() const = 0;

    /// <summary>Makes the window the progress's size.</summary>
    virtual void ShowProgress() = 0;
    virtual void DrawProgress(const MCProgressShown& shown) = 0;
};
