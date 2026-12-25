#pragma once

#include "Thumbnail.h"

#include <memory>

class MCHdPictureReader;
struct ObjectFrame;

/// <summary>
/// Port-only (Redux HD): the HD art pack's pictures of the units and buildings, for the palette's lists. Without a pack
/// there are none, and the lists show 1998's art.
/// </summary>
class EditorHdArt
{
public:
    EditorHdArt(const EditorHdArt&) = delete;
    EditorHdArt& operator=(const EditorHdArt&) = delete;

    /// <summary>The editor's one.</summary>
    static EditorHdArt& get();

    /// <summary>
    /// Finds the pack where the game does: the HD folder of the player's Redux folder, or else of the game folder
    /// <paramref name="gameFolder"/>.
    /// </summary>
    void open(const CString& gameFolder);
    /// <summary>
    /// The picture of <paramref name="frame"/>, a unit's (<paramref name="mover"/>) or a building's; empty when the pack
    /// has none.
    /// </summary>
    Thumbnail picture(const ObjectFrame& frame, bool mover) const;

private:
    EditorHdArt();
    ~EditorHdArt();

    std::unique_ptr<const MCHdPictureReader> _reader;
};
