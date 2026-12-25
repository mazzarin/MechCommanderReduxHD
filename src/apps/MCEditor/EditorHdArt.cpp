#include "stdafx.h"
#include "EditorHdArt.h"
#include "ObjectLibrary.h"
#include "TileLibrary.h"
#include "sprite/MCHdPicture.h"

#include <filesystem>
#include <format>
#include <shlobj.h>

namespace
{
    /// <summary>The player's Redux folder, in the roaming application data, and the pack's folder in it or the game's.</summary>
    constexpr wchar_t REDUX_FOLDER[] = L"MechCommander Redux";
    constexpr wchar_t PACK_FOLDER[] = L"HD";
    /// <summary>The pack's archives of the units' shapes and of the rest's, a file an appearance.</summary>
    constexpr char MOVER_SHAPES[] = "objects/shapes";
    constexpr char OBJECT_SHAPES[] = "objects/shapes90";
    /// <summary>An appearance's number is in its low 24 bits; its kind is over them.</summary>
    constexpr uint32_t APPEARANCE_NUMBER_MASK = 0xffffff;

    /// <summary>The thumbnail of <paramref name="picture"/>, or none, saying why.</summary>
    Thumbnail thumbnailOf(const std::expected<MCHdPicture, std::string>& picture)
    {
        if (!picture.has_value())
        {
            TRACE("No HD picture: %s\n", picture.error().c_str());
            return {};
        }

        return Thumbnail(*picture);
    }

    /// <summary>The player's Redux folder, or none when Windows can't say.</summary>
    std::filesystem::path reduxFolder()
    {
        PWSTR roaming = nullptr;
        std::filesystem::path folder;

        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming)))
        {
            folder = std::filesystem::path(roaming) / REDUX_FOLDER;
        }

        CoTaskMemFree(roaming);
        return folder;
    }
}

EditorHdArt::EditorHdArt() = default;
EditorHdArt::~EditorHdArt() = default;

EditorHdArt& EditorHdArt::get()
{
    static EditorHdArt art;
    return art;
}

void EditorHdArt::open(const CString& gameFolder)
{
    // The editor is multibyte: the path is in the system's code page, as std::filesystem reads a char string.
    for (const std::filesystem::path& folder : {reduxFolder(), std::filesystem::path(static_cast<LPCTSTR>(gameFolder))})
    {
        std::error_code error;

        if (!folder.empty() && std::filesystem::is_directory(folder / PACK_FOLDER, error))
        {
            _reader = std::make_unique<MCHdPictureReader>(folder / PACK_FOLDER);
            return;
        }
    }
}

Thumbnail EditorHdArt::picture(uint32_t id, const ObjectFrame& frame) const
{
    if (_reader == nullptr)
    {
        return {};
    }

    const std::string archive = std::format("{}/{}", isMoverClass(objectIdClass(id)) ? MOVER_SHAPES : OBJECT_SHAPES,
                                            frame.appearance & APPEARANCE_NUMBER_MASK);
    std::expected<MCHdPicture, std::string> picture = _reader->Read(archive, frame.packet);

    if (!picture.has_value())
    {
        return thumbnailOf(picture);
    }

    if (const std::optional<POINT> corner = objectLibrary->overShapeCorner(id))
    {
        const std::expected<MCHdPicture, std::string> over = _reader->Read(archive, frame.packet, 1);

        // The original's picture has both: better that than half of this one.
        if (!over.has_value())
        {
            return thumbnailOf(over);
        }

        LayPictureOver(*picture, *over, corner->x, corner->y);
    }

    return thumbnailOf(picture);
}

Thumbnail EditorHdArt::tile(int32_t tileId, bool overlay) const
{
    const std::span<const uint8_t> art = _reader != nullptr ? tileLibrary->tileArt(tileId) : std::span<const uint8_t>();

    if (art.empty())
    {
        return {};
    }

    return thumbnailOf(overlay ? _reader->ReadOverlay(art) : _reader->ReadGround(art));
}
