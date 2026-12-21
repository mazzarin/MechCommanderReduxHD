#pragma once
#include <SDL3/SDL_rect.h>
#include <vector>

/// <summary>Port-only: the most boxes a picture's changes are kept as (each is drawn, or sent to the graphics chip, on its own).</summary>
inline constexpr size_t MCMostChangedBoxes = 8;

/// <summary>
/// Port-only: <paramref name="box"/> added to <paramref name="boxes"/> (nothing for an empty one): joined with every box
/// it overlaps (a pixel is drawn once), and past <see cref="MCMostChangedBoxes"/> with the box their union adds least to.
/// </summary>
void MCAddChangedBox(std::vector<SDL_Rect>& boxes, SDL_Rect box);
