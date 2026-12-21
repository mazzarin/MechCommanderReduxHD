#pragma once
#include "platform/MCAddressKey.h"
#include "platform/MCChangedCells.h"
#include "vfx/MCVfx.h"

/// <summary>What the kept wipes did since the start (the tests' and the measurements').</summary>
struct MCKeptWipeCounts
{
    /// <summary>Wipes of the whole pane, and those only of what was drawn into it since the last.</summary>
    int64_t Whole = 0;
    int64_t Part = 0;
    /// <summary>The Part wipes' panes' pixels, and those they wiped.</summary>
    int64_t PartPixels = 0;
    int64_t Wiped = 0;
    /// <summary>Wipes checked pixel by pixel (<see cref="MCKeptWipe::CheckEveryWipe"/>), and how many left something.</summary>
    int64_t Checked = 0;
    int64_t Different = 0;
};

/// <summary>
/// Port-only (Redux HD; the software renderer): a pane wiped to one colour every frame before it's drawn into (the
/// view's part of the screen, to the key the world shows through): only where something was drawn into it since its
/// last wipe, as the window's marks say (<see cref="MCRenderer::ChangesOf"/>); all of it for a window without them.
/// </summary>
class MCKeptWipe
{
public:
    /// <summary>Wipes <paramref name="pane"/> to <paramref name="color"/>.</summary>
    void Wipe(const MCPane& pane, uint8_t color);

    static const MCKeptWipeCounts& Counts();

    /// <summary>For the tests: after each wipe, every pixel of the pane checked.</summary>
    static void CheckEveryWipe(bool on);

private:
    /// <summary>The pane last wiped, and its colour.</summary>
    MCAddressKey _Window;
    MCRect _Rect{};
    uint8_t _Color = 0;
    /// <summary>The window's changes up to that wipe.</summary>
    MCChangedCells::MCSeen _Seen;
    std::vector<MCRect> _Boxes;
};
