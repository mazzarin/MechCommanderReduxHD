#pragma once
#include "lib/MCOptionalRef.h"
#include "platform/MCChangedCells.h"
#include "platform/MCPresenter.h"

class MCWorkers;

/// <summary>
/// The frame's view composited at <see cref="MCFrame::OutputWidth"/> x <see cref="MCFrame::OutputHeight"/> into
/// <paramref name="pixels"/> (palette indices, the output's width a row): each output pixel shows the screen pixel under
/// its centre; where that is the key over an underlay, the underlay's pixel under the output pixel's centre, mapped
/// through the screen pixel's op table. At the view's own size this is <see cref="MCRenderer::ComposeUnderlays"/>.
/// With <paramref name="workers"/>, its rows are shared between them and the calling thread.
/// </summary>
void MCComposeScaled(const MCFrame& frame, std::vector<uint8_t>& pixels,
                     MCOptionalRef<MCWorkers> workers = std::nullopt);

/// <summary>What the composers made since the start (the tests' and the measurements').</summary>
struct MCFrameComposerCounts
{
    /// <summary>Frames composited whole, and those where only what changed was (some with nothing changed).</summary>
    int64_t Whole = 0;
    int64_t Part = 0;
    /// <summary>Why whole: another size or place (or the first), all of an underlay changed, nothing kept to compare, most of it changed.</summary>
    int64_t WholeNew = 0;
    int64_t WholeUnderlay = 0;
    int64_t WholeUnkept = 0;
    int64_t WholeBusy = 0;
    /// <summary>Frames where an op table's row changed, so all of the screen was compared.</summary>
    int64_t TablesChanged = 0;
    /// <summary>The Part frames' pixels, those composited again and those in the boxes to upload.</summary>
    int64_t PartPixels = 0;
    int64_t Composited = 0;
    int64_t Uploaded = 0;
    /// <summary>Frames compared with the composite made whole (<see cref="MCFrameComposer::CheckEveryFrame"/>), how many differed, and the first.</summary>
    int64_t Checked = 0;
    int64_t Different = 0;
    std::string First;
};

/// <summary>
/// Port-only (Redux HD; the software renderer): the picture the window shows, the screen with its underlays under it
/// (<see cref="MCComposeScaled"/>'s, or the screen at its own size), kept between frames: only what changed is
/// composited again. The screen and its ops are compared with the last frame's; an underlay's changes are its marks
/// (<see cref="MCRenderer::ChangesOf"/>), all of it changed when it has none, and where its shade (MCWindowShade: the
/// night) isn't the last frame's. A frame that changes most of the picture (a pan, a zoom) is composited whole. The
/// screen at its own size with nothing under it is the picture as it is.
/// </summary>
class MCFrameComposer
{
public:
    /// <summary>The picture, and where it changed since the last <see cref="Compose"/>.</summary>
    struct MCPicture
    {
        std::span<const uint8_t> Pixels;
        int Width = 0;
        int Height = 0;
        /// <summary>The boxes that changed (none: the picture is the last one's).</summary>
        std::span<const SDL_Rect> Changed;
    };

    MCFrameComposer();
    ~MCFrameComposer();
    MCFrameComposer(const MCFrameComposer&) = delete;
    MCFrameComposer& operator=(const MCFrameComposer&) = delete;

    /// <summary>The picture <paramref name="frame"/> shows (while the frame's pixels stay, until the next call), its rows shared with <paramref name="workers"/>.</summary>
    MCPicture Compose(const MCFrame& frame, MCOptionalRef<MCWorkers> workers = std::nullopt);

    /// <summary>The next picture is changed all over (the last wasn't uploaded, or the texture it was uploaded to is gone).</summary>
    void Forget();

    static const MCFrameComposerCounts& Counts();

    /// <summary>For the tests: each picture compared with one composited whole.</summary>
    static void CheckEveryFrame(bool on);

private:
    struct MCState;
    std::unique_ptr<MCState> _State;
};
