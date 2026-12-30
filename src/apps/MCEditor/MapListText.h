#pragma once

struct MapListing;

// Port-only (Redux HD): what the Open box says of the maps it lists, apart from its windows.

/// <summary>What <paramref name="map"/>'s mission is: a solo one, a match's, or none.</summary>
CString mapKindText(const MapListing& map);
/// <summary>Whose it is: the map maker's, added by them, or the game's.</summary>
CString mapOwnerText(const MapListing& map);
/// <summary>Its size, "240 x 240".</summary>
CString mapSizeText(const MapListing& map);
/// <summary>
/// What a search finds it by, but for the name it's shown by: its files' names, its ground's and its mission's ("m0101" and
/// "mis0101"), find one the game calls something else, and "240" the largest.
/// </summary>
CString mapSearchText(const MapListing& map);
