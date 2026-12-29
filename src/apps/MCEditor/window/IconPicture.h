#pragma once

#include <cstdint>
#include <vector>

// Port-only (Redux HD): the editor's icons (IconPaths.h) as pictures, drawn as Windows' editor draws them with GDI+.

/// <summary>
/// An icon's lines <paramref name="path"/>, <paramref name="lineWidth"/> wide on the icons' grid, in a square of
/// <paramref name="size"/> pixels: white with the lines' alpha, RGBA with the colours multiplied by it.
/// </summary>
std::vector<uint8_t> iconPicture(const char* path, float lineWidth, int32_t size);
