#include "stdafx.h"
#include "MapListText.h"
#include "EditorText.h"
#include "MapDocument.h"
#include "resource.h"

CString mapKindText(const MapListing& map)
{
    return resourceText(!map.match.has_value() ? IDS_MAP_GROUND_ONLY : *map.match ? IDS_MAP_OF_MATCH : IDS_MAP_OF_SOLO);
}

CString mapOwnerText(const MapListing& map)
{
    return resourceText(map.own ? IDS_MAP_YOURS : map.added ? IDS_MAP_ADDED : IDS_MAP_OF_GAME);
}

CString mapSizeText(const MapListing& map)
{
    CString size;
    size.Format(IDS_MAP_TILES_DD, map.tiles, map.tiles);
    return size;
}

CString mapSearchText(const MapListing& map)
{
    return mapKindText(map) + " " + mapOwnerText(map) + " " + map.name + " " + map.room.c_str() + " " +
           mapSizeText(map);
}
