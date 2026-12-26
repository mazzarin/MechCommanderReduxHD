#pragma once

#include "Thumbnail.h"

#include <filesystem>
#include <memory>

class MCHdPictureReader;
struct ObjectFrame;

/// <summary>
/// Port-only (Redux HD): the HD art pack's pictures for the palette's lists: units, buildings and the ground's art. Without a pack
/// there are none, and the lists show 1998's art.
/// </summary>
class EditorHdArt
{
public:
    EditorHdArt(const EditorHdArt&) = delete;
    EditorHdArt& operator=(const EditorHdArt&) = delete;

    /// <summary>The player's Redux folder, or none when Windows can't say.</summary>
    static std::filesystem::path playerFolder();
#ifndef _WIN32
    /// <summary>Where that is, which the program finds as the game does.</summary>
    static void setPlayerFolder(std::filesystem::path folder);
#endif

    /// <summary>The editor's one.</summary>
    static EditorHdArt& get();

    /// <summary>
    /// Finds the pack where the game does: the HD folder of the player's Redux folder, or else of the game folder
    /// <paramref name="gameFolder"/>.
    /// </summary>
    void open(const CString& gameFolder);
    /// <summary>
    /// The picture of <paramref name="frame"/>, the first of unit or building <paramref name="id"/>, with the shape the
    /// game draws over it, if any; empty when the pack has none.
    /// </summary>
    Thumbnail picture(uint32_t id, const ObjectFrame& frame) const;
    /// <summary>
    /// The picture of tile <paramref name="tileId"/> of the tile library, an overlay's (<paramref name="overlay"/>) or a
    /// terrain's; empty when the pack has none.
    /// </summary>
    Thumbnail tile(int32_t tileId, bool overlay) const;

private:
    EditorHdArt();
    ~EditorHdArt();

    std::unique_ptr<MCHdPictureReader> _reader;
};
