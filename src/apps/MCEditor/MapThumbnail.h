#pragma once

#include "Thumbnail.h"

struct MapListing;

/// <summary>
/// The minimap of <paramref name="map"/>, for the Open box: the Redux HD one a save left beside the 1998 one, else that, an
/// 8-bit colour-mapped TGA of 256 colours; empty when neither can be read.
/// </summary>
/// <remarks>
/// 0x00432190. Port-only (Redux HD): the map's own Redux HD minimap. The original showed the 1998 one through the screen's
/// palette.
/// </remarks>
Thumbnail mapThumbnail(const MapListing& map);
