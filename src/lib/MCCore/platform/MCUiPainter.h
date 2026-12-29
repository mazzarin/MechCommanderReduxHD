#pragma once

#include "platform/MCSdlHandle.h"
#include "platform/MCUiDraws.h"
#include "platform/MCUiSdl.h"
#include "platform/MCUiSoftware.h"

/// <summary>
/// Port-only (Redux HD): RmlUi's draws (platform/MCUiDraws.h) over the whole of a window that SDL's 2D renderer draws
/// alone, no game behind them (the map editor's, the first start's): by the graphics chip where the renderer has one
/// (<see cref="MCUiSdl"/>), else, or once that has failed, by the CPU (<see cref="MCUiSoftware"/>).
/// </summary>
class MCUiPainter
{
public:
    /// <summary>Draws with <paramref name="renderer"/>, which outlives this.</summary>
    explicit MCUiPainter(SDL_Renderer& renderer);
    MCUiPainter(const MCUiPainter&) = delete;
    MCUiPainter& operator=(const MCUiPainter&) = delete;

    /// <summary>Draws <paramref name="draws"/> (none: nothing), for the caller to present; or why it can't.</summary>
    std::expected<void, std::string> Draw(const std::shared_ptr<const MCUiDraws>& draws);

private:
    std::expected<void, std::string> DrawWithoutChip(const MCUiDraws& draws);

    SDL_Renderer& _Renderer;
    /// <summary>Draws on the graphics chip; none where SDL draws without one, as in a test's window.</summary>
    std::unique_ptr<MCUiSdl> _Chip;
    /// <summary>Draws in its place, and the renderer's copy of its picture.</summary>
    MCUiSoftware _Software;
    MCSdlHandle<SDL_Texture> _SoftwarePicture;
};
