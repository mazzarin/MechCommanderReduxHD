#include "stdafx.h"
#include "platform/MCUiPainter.h"

MCUiPainter::MCUiPainter(SDL_Renderer& renderer)
    : _Renderer(renderer), _Chip(MCUiSdl::DrawsOnChip(renderer) ? std::make_unique<MCUiSdl>(renderer) : nullptr)
{
}

std::expected<void, std::string> MCUiPainter::Draw(const std::shared_ptr<const MCUiDraws>& draws)
{
    if (draws == nullptr)
    {
        return {};
    }

    if (_Chip == nullptr)
    {
        return DrawWithoutChip(*draws);
    }

    auto drawn = _Chip->Draw(draws, 1.0f);

    // The renderer runs what it was given only later, and the present says nothing of a failure then: run here, as the
    // game's own menus are (MCSdlPresenter).
    if (drawn && !SDL_FlushRenderer(&_Renderer))
    {
        drawn = std::unexpected(MCUiSdl::MCFailure{.What = SDL_GetError(), .PartlyDrawn = true});
    }

    if (!drawn)
    {
        SDL_Log("The window's picture isn't drawn by the graphics chip (%s): the CPU draws it",
                drawn.error().What.c_str());
        _Chip.reset();
        // This one too: a window that waits for the player draws no next until something happens.
        return DrawWithoutChip(*draws);
    }

    return {};
}

std::expected<void, std::string> MCUiPainter::DrawWithoutChip(const MCUiDraws& draws)
{
    // SDL draws small triangles with gaps between them: the menus' own drawing has none.
    if (auto drawn = _Software.Draw(draws); !drawn)
    {
        return drawn;
    }

    const SDL_Surface& picture = *_Software.Picture();

    if (_SoftwarePicture == nullptr || _SoftwarePicture->w != picture.w || _SoftwarePicture->h != picture.h)
    {
        _SoftwarePicture.reset(
            SDL_CreateTexture(&_Renderer, picture.format, SDL_TEXTUREACCESS_STREAMING, picture.w, picture.h));
    }

    if (_SoftwarePicture == nullptr ||
        !SDL_SetTextureBlendMode(_SoftwarePicture.get(), SDL_BLENDMODE_BLEND_PREMULTIPLIED) ||
        !SDL_UpdateTexture(_SoftwarePicture.get(), nullptr, picture.pixels, picture.pitch) ||
        !SDL_RenderTexture(&_Renderer, _SoftwarePicture.get(), nullptr, nullptr))
    {
        return std::unexpected(SDL_GetError());
    }

    return {};
}
