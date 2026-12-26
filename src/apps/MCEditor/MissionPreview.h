#pragma once

#include "Thumbnail.h"

#include <utility>

// The Select Mission dialog's picture of the chosen map (0x00431fe0-0x00432540, its virtual table at 0x004fe110). Its
// source file name wasn't kept; the names are the port's.

/// <summary>A static control that shows a map's minimap, its shape kept.</summary>
/// <remarks>
/// Port-only (Redux HD): the map's own Redux HD minimap where a save left one beside the 1998 one. The original stretched
/// the 1998 one over the control through the screen's palette.
/// </remarks>
class MissionPreview : public CStatic
{
public:
    /// <summary>Takes a map's minimap (MapThumbnail.h) for the next paint, which the caller asks for.</summary>
    void show(Thumbnail picture) { _picture = std::move(picture); }
    /// <summary>Has no picture.</summary>
    void clear() { _picture = {}; }

protected:
    /// <summary>Draws the picture in the control's middle.</summary>
    /// <remarks>0x00432360.</remarks>
    afx_msg void OnPaint();

    DECLARE_MESSAGE_MAP()

private:
    Thumbnail _picture;
};
