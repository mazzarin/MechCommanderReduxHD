#include "stdafx.h"
#include "PieceCatalog.h"
#include "EditorHdArt.h"
#include "EditorPalette.h"
#include "ObjectLibrary.h"
#include "TileLibrary.h"

namespace
{
    /// <summary>The names of the pages: strings one after another.</summary>
    constexpr UINT FIRST_PAGE_NAME = IDS_TAB_TERRAINS;
    /// <summary>The first commands of a terrain's, overlay's, overlay layout's, building's and unit's pictures.</summary>
    constexpr UINT FIRST_TERRAIN_COMMAND = 6000;
    constexpr UINT FIRST_OVERLAY_COMMAND = 5000;
    constexpr UINT FIRST_LAYOUT_COMMAND = 10000;
    constexpr UINT FIRST_BUILDING_COMMAND = 0x66;
    constexpr UINT FIRST_UNIT_COMMAND = 200;
    /// <summary>A terrain command's variant is in bits 4-7 of its offset; the texture in bits 0-3.</summary>
    constexpr int TERRAIN_VARIANT_SHIFT = 4;
    /// <summary>The second bridge's kind has this bit.</summary>
    constexpr int32_t SECOND_BRIDGE_BIT = 0x20;
    /// <summary>The looks of the concrete and crop textures; the others have one.</summary>
    constexpr int32_t CONCRETE_VARIANTS = 5;
    constexpr int32_t CROP_VARIANTS = 2;
    /// <summary>The overlay kinds the pages look at.</summary>
    constexpr int32_t PAGE_OVERLAY_KINDS = 11;
    /// <summary>An overlay's layouts: each of a tile's four corners on or off.</summary>
    constexpr size_t CORNERS = 4;
    constexpr int32_t OVERLAY_CORNER_SETS = 1 << CORNERS;
    /// <summary>The size the pictures are drawn at, and the colour of what they leave.</summary>
    constexpr LONG PICTURE_SIZE = 48;
    constexpr int32_t PICTURE_BACKGROUND = 0xe7;
    constexpr int32_t NO_BACKGROUND = -1;

    /// <summary>A string resource's text.</summary>
    CString loadText(UINT id)
    {
        CString text;
        text.LoadString(id);
        return text;
    }

    /// <summary>The overlay kinds of the pages that the map's tiles have.</summary>
    std::vector<int32_t> pageOverlayKinds()
    {
        std::vector<int32_t> kinds;

        for (int32_t kind = 0; kind < PAGE_OVERLAY_KINDS; kind++)
        {
            if (tileLibrary->overlays[kind][0] != nullptr)
            {
                kinds.push_back(kind);
            }
        }

        return kinds;
    }

    /// <summary>The object id of building type <paramref name="type"/> of group <paramref name="group"/>.</summary>
    uint32_t buildingId(int32_t group, int32_t type)
    {
        const ObjectType& objectType =
            objectLibrary->objectGroups[static_cast<size_t>(group)].types[static_cast<size_t>(type)];
        return makeObjectId(static_cast<uint32_t>(group), static_cast<uint32_t>(type), 0,
                            static_cast<uint32_t>(objectType.objectClass));
    }

    /// <summary>The object id of unit type <paramref name="type"/> of group <paramref name="group"/>.</summary>
    uint32_t unitId(int32_t group, int32_t type)
    {
        return objectLibrary->moverGroups[static_cast<size_t>(group)]
            .types[static_cast<size_t>(type)]
            .frames[0]
            .slots[0]
            .id;
    }

    /// <summary>The groups of the page of buildings or units.</summary>
    const std::vector<ObjectGroup>& groupsOf(PiecePage page)
    {
        return page == PiecePage::Units ? objectLibrary->moverGroups : objectLibrary->objectGroups;
    }

    /// <summary>The corners <paramref name="art"/>'s layout is chosen by, or null.</summary>
    const int32_t* cornersOf(const PieceArt& art)
    {
        return art.corners.has_value() ? art.corners->data() : nullptr;
    }

    /// <summary>The tile <paramref name="piece"/> is drawn from, NO_TILE for none; a terrain's or overlay's.</summary>
    int32_t tileOf(const Piece& piece)
    {
        return piece.page == PiecePage::Terrains
                   ? tileLibrary->textureTile(static_cast<uint8_t>(piece.art.kind), piece.art.look)
                   : tileLibrary->overlayTile(piece.art.kind, cornersOf(piece.art));
    }

    std::vector<Piece> terrains()
    {
        std::vector<Piece> pieces;

        for (uint8_t texture = 0; texture < TEXTURE_SLOTS; texture++)
        {
            const auto* set = static_cast<const PureTileSet*>(tileLibrary->sets[texture][texture]);

            // Cliffs have no tiles of their own: their name is the map's tiles' string.
            if (set == nullptr && texture != TEXTURE_CLIFF)
            {
                continue;
            }

            const CString name = texture == TEXTURE_CLIFF
                                     ? loadText(texture + IDS_DIRT + static_cast<UINT>(tileSetStringOffset))
                                     : CString(set->name);
            int32_t variants = 1;

            if (texture == TEXTURE_CONC)
            {
                variants = CONCRETE_VARIANTS;
            }
            else if (texture == TEXTURE_CROP)
            {
                variants = CROP_VARIANTS;
            }

            for (int32_t variant = 0; variant < variants; variant++)
            {
                // Concrete's and the crops' looks count from 1, as their tool takes them (ConcreteTool); the others have
                // none.
                const int32_t look = variants > 1 ? variant + 1 : 0;
                CString lookName = name;

                if (look > 0)
                {
                    lookName.AppendFormat(" %d", look);
                }

                pieces.push_back(
                    {.page = PiecePage::Terrains,
                     .command = FIRST_TERRAIN_COMMAND + (static_cast<UINT>(look) << TERRAIN_VARIANT_SHIFT | texture),
                     .data = look,
                     .name = lookName,
                     .art = {.kind = texture, .look = variant}});
            }
        }

        return pieces;
    }

    std::vector<Piece> overlays()
    {
        std::vector<Piece> pieces;
        const auto add = [&pieces](int32_t command, const CString& name, const PieceArt& art)
        {
            pieces.push_back({.page = PiecePage::Overlays,
                              .command = FIRST_OVERLAY_COMMAND + static_cast<UINT>(command),
                              .data = command,
                              .name = name,
                              .art = art});
        };

        const std::vector<int32_t> kinds = pageOverlayKinds();

        for (const int32_t kind : kinds)
        {
            if (kind != OVERLAY_RAIL_BRIDGE && kind != OVERLAY_BRIDGE && kind != OVERLAY_RAILROAD)
            {
                add(kind, tileLibrary->overlayName(kind), {.kind = kind});
            }
        }

        // The bridge has a picture for each of its two directions.
        if (std::ranges::contains(kinds, OVERLAY_BRIDGE))
        {
            const CString name = tileLibrary->overlayName(OVERLAY_BRIDGE);
            constexpr std::array<int32_t, CORNERS> FIRST_DIRECTION = {OVERLAY_BRIDGE, OVERLAY_NONE, OVERLAY_BRIDGE,
                                                                      OVERLAY_NONE};
            constexpr std::array<int32_t, CORNERS> SECOND_DIRECTION = {OVERLAY_NONE, OVERLAY_BRIDGE, OVERLAY_NONE,
                                                                       OVERLAY_BRIDGE};
            add(OVERLAY_BRIDGE, name + " 1", {.kind = OVERLAY_BRIDGE, .corners = FIRST_DIRECTION});
            add(OVERLAY_BRIDGE | SECOND_BRIDGE_BIT, name + " 2", {.kind = OVERLAY_BRIDGE, .corners = SECOND_DIRECTION});
        }

        return pieces;
    }

    /// <summary>The layouts of the overlay <paramref name="kind"/>, the page's kind <paramref name="index"/>.</summary>
    std::vector<Piece> layouts(int32_t kind, int32_t index)
    {
        std::vector<Piece> pieces;

        for (int32_t set = 0; set < OVERLAY_CORNER_SETS; set++)
        {
            std::array<int32_t, CORNERS> corners;

            for (size_t corner = 0; corner < CORNERS; corner++)
            {
                corners[corner] = (set >> corner & 1) != 0 ? kind : OVERLAY_NONE;
            }

            pieces.push_back({.page = PiecePage::Force,
                              .kind = index,
                              .command = FIRST_LAYOUT_COMMAND + static_cast<UINT>(set),
                              .data = kind,
                              .art = {.kind = kind, .corners = corners}});
        }

        return pieces;
    }

    /// <summary>The buildings or units of group <paramref name="group"/>.</summary>
    std::vector<Piece> objectsOf(PiecePage page, int32_t group)
    {
        const bool units = page == PiecePage::Units;
        const std::vector<ObjectType>& types = groupsOf(page)[static_cast<size_t>(group)].types;
        std::vector<Piece> pieces;

        for (int32_t type = 0; type < static_cast<int32_t>(types.size()); type++)
        {
            pieces.push_back(
                {.page = page,
                 .kind = group,
                 .command = (units ? FIRST_UNIT_COMMAND : FIRST_BUILDING_COMMAND) + static_cast<UINT>(type),
                 .data = type,
                 .name = types[static_cast<size_t>(type)].name.c_str(),
                 .art = {.id = units ? unitId(group, type) : buildingId(group, type)}});
        }

        return pieces;
    }

    /// <summary>The bitmap header the pictures are drawn with: the editor's palette, at one size.</summary>
    std::vector<uint8_t> pictureHeader()
    {
        std::vector<uint8_t> header(BITMAP_INFO_ALLOC_SIZE);
        std::memcpy(header.data(), editorPalette->bitmapInfo, header.size());
        auto* info = reinterpret_cast<BITMAPINFO*>(header.data());
        info->bmiHeader.biWidth = PICTURE_SIZE;
        info->bmiHeader.biHeight = -PICTURE_SIZE;
        info->bmiHeader.biSizeImage = 0;
        return header;
    }

    /// <summary>A terrain's or overlay's picture, 1998's where the HD art pack has none. It counts uses of the tile.</summary>
    Thumbnail tilePicture(const Piece& piece, int32_t tileId, HDC dc, BITMAPINFO* info)
    {
        const bool terrain = piece.page == PiecePage::Terrains;
        Thumbnail picture = EditorHdArt::get().tile(tileId, !terrain);

        if (!picture.isEmpty())
        {
            // A use, as drawing 1998's is: a saved map lists the tiles in use, which the pack mustn't change.
            tileLibrary->getTileData(tileId);
        }
        else if (terrain)
        {
            picture = Thumbnail(
                tileLibrary->drawTextureThumbnail(dc, static_cast<uint8_t>(piece.art.kind), info, piece.art.look),
                NO_BACKGROUND);
        }
        else
        {
            picture = Thumbnail(tileLibrary->drawOverlayThumbnail(dc, piece.art.kind, info, cornersOf(piece.art)),
                                PICTURE_BACKGROUND);
        }

        // One more: 1998's palette drew each picture again for its greyed button.
        tileLibrary->getTileData(tileId);
        return picture;
    }

    /// <summary>A building's or unit's picture, 1998's where the HD art pack has none.</summary>
    Thumbnail objectPicture(const Piece& piece, HDC dc, BITMAPINFO* info)
    {
        const ObjectType& type =
            groupsOf(piece.page)[static_cast<size_t>(piece.kind)].types[static_cast<size_t>(piece.data)];
        Thumbnail picture = EditorHdArt::get().picture(piece.art.id, type.frames[0]);

        if (picture.isEmpty())
        {
            picture = Thumbnail(piece.page == PiecePage::Units
                                    ? objectLibrary->drawMoverThumbnail(dc, piece.art.id, info)
                                    : objectLibrary->drawTypeThumbnail(dc, piece.kind, piece.data, info),
                                PICTURE_BACKGROUND);
        }

        return picture;
    }
}

CString pageName(PiecePage page)
{
    return loadText(FIRST_PAGE_NAME + static_cast<UINT>(page));
}

std::vector<PieceKind> kindsOf(PiecePage page)
{
    std::vector<PieceKind> kinds;

    if (page == PiecePage::Force)
    {
        for (const int32_t kind : pageOverlayKinds())
        {
            if (kind != OVERLAY_RAIL_BRIDGE && kind != OVERLAY_RAILROAD)
            {
                kinds.push_back({tileLibrary->overlayName(kind), kind});
            }
        }

        std::ranges::sort(kinds, [](const PieceKind& left, const PieceKind& right)
                          { return left.name.CompareNoCase(right.name) < 0; });
    }
    else if (page == PiecePage::Buildings || page == PiecePage::Units)
    {
        for (const ObjectGroup& group : groupsOf(page))
        {
            kinds.push_back({group.name.c_str(), static_cast<int32_t>(kinds.size())});
        }
    }

    return kinds;
}

std::vector<Piece> piecesOf(PiecePage page, int32_t kind)
{
    std::vector<Piece> pieces;

    if (page == PiecePage::Buildings || page == PiecePage::Units)
    {
        return static_cast<size_t>(kind) < groupsOf(page).size() ? objectsOf(page, kind) : pieces;
    }

    if (page == PiecePage::Force)
    {
        const std::vector<PieceKind> kinds = kindsOf(page);

        if (static_cast<size_t>(kind) < kinds.size())
        {
            pieces = layouts(kinds[static_cast<size_t>(kind)].value, kind);
        }
    }
    else
    {
        pieces = page == PiecePage::Terrains ? terrains() : overlays();
    }

    std::erase_if(pieces, [](const Piece& piece) { return tileOf(piece) == NO_TILE; });
    return pieces;
}

Thumbnail pictureOf(const Piece& piece, PictureUse use)
{
    std::vector<uint8_t> header = pictureHeader();
    auto* info = reinterpret_cast<BITMAPINFO*>(header.data());
    const HDC dc = CreateCompatibleDC(nullptr);
    Thumbnail picture;

    if (piece.page == PiecePage::Buildings || piece.page == PiecePage::Units)
    {
        const ShapeSlot* slot = objectLibrary->getShapeSlot(piece.art.id);
        const bool wasLoaded = slot->shape != nullptr;
        picture = objectPicture(piece, dc, info);

        if (use == PictureUse::NotCounted && !wasLoaded)
        {
            objectLibrary->freeShapes(piece.art.id);
        }
    }
    else if (const int32_t tileId = tileOf(piece); tileId != NO_TILE)
    {
        const int32_t uses = tileLibrary->tiles[static_cast<size_t>(tileId)].refCount;
        picture = tilePicture(piece, tileId, dc, info);

        if (use == PictureUse::NotCounted)
        {
            tileLibrary->tiles[static_cast<size_t>(tileId)].refCount = uses;
        }
    }

    DeleteDC(dc);
    return picture;
}
