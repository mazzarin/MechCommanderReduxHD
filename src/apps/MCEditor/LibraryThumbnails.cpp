#include "stdafx.h"
#include "EditorUtil.h"
#include "ObjectLibrary.h"
#include "TileLibrary.h"
#include "vfx/vfxnshape.h"
#include "vfx/vfxtile.h"

// The pictures of the libraries' textures, overlays, buildings and units, as bitmaps: apart from the libraries
// (TileLibrary.cpp, ObjectLibrary.cpp), which build without Windows' drawing (mc_editor).

namespace
{
    /// <summary>The colour a thumbnail's background is filled with.</summary>
    inline constexpr uint8_t THUMBNAIL_BACKGROUND = 0xe7;
    /// <summary>The size of a BITMAPINFO with a 256-colour table, as the thumbnail code copies it.</summary>
    inline constexpr size_t BITMAPINFO_256_SIZE = 0x428;

    /// <summary>A little-endian 32-bit value of a shape table.</summary>
    int32_t read32(const uint8_t* p)
    {
        int32_t value;
        std::memcpy(&value, p, sizeof(value));
        return value;
    }

    /// <summary>The pixels a shape covers, about its hot spot: each edge's last.</summary>
    struct ShapeBounds
    {
        int32_t left;
        int32_t top;
        int32_t right;
        int32_t bottom;
    };

    /// <summary>The bounds of shape <paramref name="number"/> of <paramref name="table"/>.</summary>
    ShapeBounds boundsOfShape(const uint8_t* table, int32_t number)
    {
        const uint8_t* shape = table + read32(table + 8 + number * 8);
        return {.left = read32(shape + 0x08),
                .top = read32(shape + 0x0c),
                .right = read32(shape + 0x10),
                .bottom = read32(shape + 0x14)};
    }
}

HBITMAP TileLibrary::drawTextureThumbnail(HDC dc, uint8_t texture, BITMAPINFO* info, int32_t variant)
{
    const uint8_t* tile = getTileData(textureTile(texture, variant));

    // Original behaviour: a texture with no tile is drawn from a null pointer (a crash); the port draws nothing.
    if (tile == nullptr)
    {
        return nullptr;
    }

    const uint8_t tileHeight = tile[2];
    const LONG height = info->bmiHeader.biHeight;
    void* bits = nullptr;
    const HBITMAP bitmap = CreateDIBSection(dc, info, DIB_RGB_COLORS, &bits, nullptr, 0);

    if (bitmap == nullptr)
    {
        return nullptr;
    }

    VFX_nTile_draw(static_cast<uint8_t*>(bits), info->bmiHeader.biWidth, -info->bmiHeader.biHeight, tile, 0,
                   -static_cast<int32_t>(tileHeight >> 1) - height / 2, nullptr, VFX_NO_OUTLINE);
    return bitmap;
}

HBITMAP TileLibrary::drawOverlayThumbnail(HDC dc, int32_t kind, BITMAPINFO* info, const int32_t* corners)
{
    // EB-143 fixed: the original's canvas, 128 pixels wide, cut the forest, the roads and the runway off at the right.
    constexpr int32_t CANVAS_SIZE = 0x100;
    // The colour the canvas is cleared to.
    constexpr uint8_t BACKGROUND = 0xe7;
    const uint8_t* table = getTileData(overlayTile(kind, corners));

    if (table == nullptr)
    {
        return nullptr;
    }

    std::vector<uint8_t> canvas(static_cast<size_t>(CANVAS_SIZE) * CANVAS_SIZE, BACKGROUND);
    const uint8_t* shape = table + read32(table + 8);
    int16_t hotX;
    int16_t hotY;
    std::memcpy(&hotX, shape + 4, sizeof(hotX));
    std::memcpy(&hotY, shape + 6, sizeof(hotY));
    VFX_nShape_draw(canvas.data(), CANVAS_SIZE, CANVAS_SIZE, table, 0, hotX, hotY, nullptr);

    // Port: the bitmap is what was drawn, unshrunk: the button fits it to itself (Thumbnail).
    int32_t left = CANVAS_SIZE;
    int32_t right = -1;
    int32_t top = CANVAS_SIZE;
    int32_t bottom = -1;

    for (int32_t y = 0; y < CANVAS_SIZE; y++)
    {
        for (int32_t x = 0; x < CANVAS_SIZE; x++)
        {
            if (canvas[static_cast<size_t>(y) * CANVAS_SIZE + x] != BACKGROUND)
            {
                left = (std::min)(left, x);
                right = (std::max)(right, x);
                top = (std::min)(top, y);
                bottom = y;
            }
        }
    }

    if (bottom < top)
    {
        return nullptr;
    }

    const int32_t width = right - left + 1;
    const int32_t height = bottom - top + 1;
    std::vector<uint8_t> header(BITMAPINFO_256_SIZE);
    std::memcpy(header.data(), info, BITMAPINFO_256_SIZE);
    auto* pictureInfo = reinterpret_cast<BITMAPINFO*>(header.data());
    pictureInfo->bmiHeader.biWidth = width;
    pictureInfo->bmiHeader.biHeight = -height;
    pictureInfo->bmiHeader.biSizeImage = 0;
    void* bits = nullptr;
    const HBITMAP picture = CreateDIBSection(dc, pictureInfo, DIB_RGB_COLORS, &bits, nullptr, 0);

    if (picture == nullptr)
    {
        return nullptr;
    }

    // A bitmap's lines are whole 32-bit words.
    const size_t stride = (static_cast<size_t>(width) + 3) & ~static_cast<size_t>(3);

    for (int32_t y = 0; y < height; y++)
    {
        std::memcpy(static_cast<uint8_t*>(bits) + static_cast<size_t>(y) * stride,
                    canvas.data() + static_cast<size_t>(top + y) * CANVAS_SIZE + left, static_cast<size_t>(width));
    }

    return picture;
}

HBITMAP ObjectLibrary::drawTypeThumbnail(HDC dc, int32_t group, int32_t type, BITMAPINFO* info)
{
    ObjectFrame& frame = objectGroups[group].types[type].frames[0];
    return drawSlotThumbnail(dc, &frame.slots[0], info,
                             (static_cast<uint32_t>(group) << 8 | static_cast<uint32_t>(type)) << 16);
}

HBITMAP ObjectLibrary::drawMoverThumbnail(HDC dc, uint32_t id, BITMAPINFO* info)
{
    ObjectFrame& frame = moverGroups[objectIdGroup(id)].types[objectIdType(id)].frames[0];
    return drawSlotThumbnail(dc, &frame.slots[0], info, id);
}

HBITMAP ObjectLibrary::drawSlotThumbnail(HDC dc, ShapeSlot* slot, BITMAPINFO* info, uint32_t id)
{
    const uint8_t* table = slot->shape;

    if (table == nullptr)
    {
        table = getShape(id);
    }

    // Original behaviour (EB-024): no check that the shape could be read.
    if (table == nullptr)
    {
        return nullptr;
    }

    if (slot->shape == nullptr)
    {
        slot->shape = objectLibrary->getShape(slot->id);
    }

    ShapeBounds bounds = boundsOfShape(table, 0);

    // EB-203 fixed: the original gives the picture the first shape's bounds, which a windmill's sails, a derrick's arm
    // and other second shapes reach past.
    if (slot->delta)
    {
        const ShapeBounds second = boundsOfShape(table, 1);
        bounds = {.left = (std::min)(bounds.left, second.left),
                  .top = (std::min)(bounds.top, second.top),
                  .right = (std::max)(bounds.right, second.right),
                  .bottom = (std::max)(bounds.bottom, second.bottom)};
    }

    const int32_t width = bounds.right - bounds.left + 1;
    const int32_t height = bounds.bottom - bounds.top + 1;

    if (width <= 0 || height <= 0)
    {
        return nullptr;
    }

    // The shape is drawn at its own size, its rows whole double words, then copied or shrunk into the thumbnail.
    const int32_t pitch = width / 4 * 4 + 4;
    std::vector<uint8_t> header(BITMAPINFO_256_SIZE);
    std::memcpy(header.data(), info, header.size());
    auto* drawn = reinterpret_cast<BITMAPINFO*>(header.data());
    drawn->bmiHeader.biWidth = pitch;
    drawn->bmiHeader.biHeight = -height;
    drawn->bmiHeader.biSizeImage = 0;
    void* thumbnailBits = nullptr;
    void* drawnBits = nullptr;
    const HBITMAP thumbnail = CreateDIBSection(dc, info, DIB_RGB_COLORS, &thumbnailBits, nullptr, 0);
    const HBITMAP drawnBitmap = CreateDIBSection(dc, drawn, DIB_RGB_COLORS, &drawnBits, nullptr, 0);

    if (thumbnail == nullptr || drawnBitmap == nullptr)
    {
        DeleteObject(thumbnail);
        DeleteObject(drawnBitmap);
        return nullptr;
    }

    const int32_t thumbnailWidth = info->bmiHeader.biWidth;
    const int32_t thumbnailHeight = -info->bmiHeader.biHeight;
    std::memset(drawnBits, THUMBNAIL_BACKGROUND, static_cast<size_t>(pitch) * static_cast<size_t>(height));
    std::memset(thumbnailBits, THUMBNAIL_BACKGROUND,
                static_cast<size_t>(thumbnailWidth) * static_cast<size_t>(thumbnailHeight));

    drawShape(static_cast<uint8_t*>(drawnBits), pitch, height, slot->shape, 0, -bounds.left, -bounds.top);

    if (slot->delta)
    {
        drawShape(static_cast<uint8_t*>(drawnBits), pitch, height, slot->shape, 1, -bounds.left, -bounds.top);
    }

    // EB-203 fixed: the original stretches the shape over the whole thumbnail, a small one (an Elemental, a car) to twice
    // its height and at the left. It goes in the middle in its own proportions, and only shrinks.
    const double scale =
        (std::min)({1.0, static_cast<double>(thumbnailWidth) / width, static_cast<double>(thumbnailHeight) / height});
    const int32_t shownWidth = (std::max)(static_cast<int32_t>(width * scale), 1);
    const int32_t shownHeight = (std::max)(static_cast<int32_t>(height * scale), 1);
    const HDC drawnDC = CreateCompatibleDC(dc);
    const HGDIOBJ oldThumbnailObject = SelectObject(dc, thumbnail);
    const HGDIOBJ oldDrawnObject = SelectObject(drawnDC, drawnBitmap);
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchBlt(dc, (thumbnailWidth - shownWidth) / 2, (thumbnailHeight - shownHeight) / 2, shownWidth, shownHeight,
               drawnDC, 0, 0, width, height, SRCCOPY);
    SelectObject(dc, oldThumbnailObject);
    SelectObject(drawnDC, oldDrawnObject);
    DeleteObject(drawnBitmap);
    DeleteDC(drawnDC);
    return thumbnail;
}
