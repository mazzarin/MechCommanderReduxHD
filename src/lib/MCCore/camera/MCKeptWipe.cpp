#include "stdafx.h"
#include "camera/MCKeptWipe.h"
#include "platform/MCNeverDestroyed.h"
#include "platform/MCRenderer.h"
#include "vfx/MCVfxFunctions.h"

namespace
{
    bool CheckingEveryWipe = false;

    MCKeptWipeCounts& Made()
    {
        static MCNeverDestroyed<MCKeptWipeCounts> counts;
        return *counts;
    }

    int64_t Area(const MCRect& rect)
    {
        return static_cast<int64_t>(rect.X1 - rect.X0 + 1) * (rect.Y1 - rect.Y0 + 1);
    }

    /// <summary>Whether <paramref name="rect"/> of <paramref name="window"/> is all <paramref name="color"/>, with no op.</summary>
    bool IsWiped(const MCWindow& window, const MCRect& rect, uint8_t color)
    {
        if (rect.X1 < rect.X0 || rect.Y1 < rect.Y0)
        {
            return true;
        }

        const std::span<const uint8_t> pixels = window.Bytes();
        const std::span<const uint8_t> ops = MCRenderer::OpPlane(window);
        const auto stride = static_cast<size_t>(window.XMax + 1);
        const auto width = static_cast<size_t>(rect.X1 - rect.X0 + 1);

        for (int32_t y = rect.Y0; y <= rect.Y1; ++y)
        {
            const size_t at = static_cast<size_t>(y) * stride + static_cast<size_t>(rect.X0);

            if (!std::ranges::all_of(pixels.subspan(at, width), [color](uint8_t pixel) { return pixel == color; }) ||
                (!ops.empty() && std::ranges::any_of(ops.subspan(at, width), std::identity{})))
            {
                return false;
            }
        }

        return true;
    }
}

void MCKeptWipe::Wipe(const MCPane& pane, uint8_t color)
{
    const std::shared_ptr<MCWindow> window = pane.Window.lock();

    if (window == nullptr || window->Pixels == nullptr || window->View.has_value())
    {
        VfxPaneWipe(pane, color);
        return;
    }

    // The pane's part of the window, as VfxPaneWipe cuts it.
    const MCRect rect{std::max(pane.X0, 0), std::max(pane.Y0, 0), std::min(pane.X1, window->XMax),
                      std::min(pane.Y1, window->YMax)};
    const MCOptionalRef<MCChangedCells> changes = MCRenderer::ChangesOf(*window);
    const bool same = _Window == MCAddressKey::Of(*window) && _Color == color && _Rect.X0 == rect.X0 &&
                      _Rect.Y0 == rect.Y0 && _Rect.X1 == rect.X1 && _Rect.Y1 == rect.Y1;
    MCKeptWipeCounts& counts = Made();

    if (rect.X1 < rect.X0 || rect.Y1 < rect.Y0 || !changes.has_value() ||
        !changes->get().Is(window->XMax + 1, window->YMax + 1) || !same || changes->get().AllSince(_Seen))
    {
        VfxPaneWipe(pane, color);
        counts.Whole++;
    }
    else
    {
        // Gathered first: a wipe marks the cells it reaches too.
        _Boxes.clear();
        changes->get().EachRunSince(_Seen,
                                    [&](int32_t cellRow, int32_t first, int32_t last)
                                    {
                                        const MCRect cells = MCChangedCells::BoxOf(cellRow, first, last);
                                        const MCRect box{std::max(cells.X0, rect.X0), std::max(cells.Y0, rect.Y0),
                                                         std::min(cells.X1, rect.X1), std::min(cells.Y1, rect.Y1)};

                                        if (box.X1 >= box.X0 && box.Y1 >= box.Y0)
                                        {
                                            _Boxes.push_back(box);
                                        }
                                    });

        for (const MCRect& box : _Boxes)
        {
            MCPane cut = pane;
            cut.X0 = box.X0;
            cut.Y0 = box.Y0;
            cut.X1 = box.X1;
            cut.Y1 = box.Y1;
            VfxPaneWipe(cut, color);
            counts.Wiped += Area(box);
        }

        counts.Part++;
        counts.PartPixels += Area(rect);
    }

    _Window = MCAddressKey::Of(*window);
    _Rect = rect;
    _Color = color;
    _Seen = changes.has_value() ? changes->get().Look() : MCChangedCells::MCSeen{};

    if (CheckingEveryWipe && changes.has_value())
    {
        counts.Checked++;
        counts.Different += IsWiped(*window, rect, color) ? 0 : 1;
    }
}

const MCKeptWipeCounts& MCKeptWipe::Counts()
{
    return Made();
}

void MCKeptWipe::CheckEveryWipe(bool on)
{
    CheckingEveryWipe = on;
}
