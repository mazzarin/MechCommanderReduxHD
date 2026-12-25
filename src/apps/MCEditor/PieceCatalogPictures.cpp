#include "stdafx.h"
#include "PieceCatalog.h"
#include "EditorHdArt.h"
#include "EditorPalette.h"
#include "ObjectLibrary.h"
#include "TileLibrary.h"

// The pictures of the Map Features palette's pieces: apart from what the palette can place (PieceCatalog.cpp), which
// builds without Windows' drawing (mc_editor).

namespace
{
    /// <summary>The size the pictures are drawn at, and the colour of what they leave.</summary>
    constexpr LONG PICTURE_SIZE = 48;
    constexpr int32_t PICTURE_BACKGROUND = 0xe7;
    constexpr int32_t NO_BACKGROUND = -1;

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
