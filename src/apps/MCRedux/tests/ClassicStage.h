#pragma once
#include <cstdint>
#include <functional>
#include <utility>

/// <summary>
/// Port-only (CLASSIC): what the CLASSIC screens' tests share: release 12's 640x480 coordinates in a window of any shape,
/// and the mouse moved, clicked and dragged there as its player does.
/// </summary>
namespace MCClassicStage
{
    /// <summary>
    /// A frame's time, and the frames a drag takes to move (RmlUi's drag starts once the mouse moves): the room's, and
    /// release 12's logistics test's (its Drag's eight steps).
    /// </summary>
    inline constexpr float Frame = 1.0f / 15.0f;
    inline constexpr int32_t DragFrames = 4;
    inline constexpr int32_t LogisticsDragFrames = 8;
    inline constexpr uint8_t LeftButton = 1;

    /// <summary>The menus' window in pixels.</summary>
    std::pair<int32_t, int32_t> WindowPixels();

    /// <summary>
    /// How much wider than 640 CLASSIC's campaign stage is now (a page in a window wider than 4:3), 0 on any other
    /// screen.
    /// </summary>
    int32_t StageExtra();

    /// <summary>The rows of 1998's right part CLASSIC's campaign page cuts off at the stage's bottom; 0 on any other screen.</summary>
    int32_t PaneCut();

    /// <summary>A point <paramref name="y"/> of release 12's right part kept above where a wide stage cuts it off.</summary>
    int32_t AbovePaneCut(int32_t y);

    /// <summary>
    /// A point of CLASSIC's 640x480 stage, the middle of its pixel, in the window's pixels; with
    /// <paramref name="centred"/>, a point of a box a wide stage centres (the purchase dialog, the message box).
    /// </summary>
    std::pair<float, float> OnStage(int32_t x, int32_t y, bool centred = false);

    /// <summary>The mouse moved to a stage pixel.</summary>
    void StageMove(int32_t x, int32_t y);

    /// <summary>The left button pressed and let go at a stage pixel (<paramref name="centred"/>: OnStage's).</summary>
    void StageClick(int32_t x, int32_t y, bool centred = false);

    /// <summary>The right button pressed and let go at a stage pixel.</summary>
    void StageRightClick(int32_t x, int32_t y);

    /// <summary>
    /// A drag on the stage in <paramref name="steps"/> moves, each at a stage pixel, as release 12's test's Drag; the
    /// button still down at its end when <paramref name="release"/> is false (<see cref="StageLetGo"/>).
    /// </summary>
    void StageDrag(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t steps = DragFrames, bool release = true);

    /// <summary>The left button let go at a stage pixel, where the drag ended.</summary>
    void StageLetGo(int32_t x, int32_t y);

    /// <summary>Frames run with the menus' clock <paramref name="seconds"/> on, each a small part of them.</summary>
    class MCScrollClock
    {
    public:
        MCScrollClock();
        ~MCScrollClock();
        MCScrollClock(const MCScrollClock&) = delete;
        MCScrollClock& operator=(const MCScrollClock&) = delete;
        void Run(double seconds);
        /// <summary>On by <paramref name="seconds"/>, the next event's frame the one that sees it.</summary>
        void Add(double seconds) { _Now += seconds; }

    private:
        double _Now = 0.0;
    };

    /// <summary>
    /// A list CLASSIC draws itself, the point <paramref name="at"/> (the window's pixels) on its rows, scrolled each way a
    /// player does: the wheel turned; the wheel pressed and the mouse moved away, until it's let go; the wheel clicked and
    /// the mouse moved, until the next press; a finger. <paramref name="offset"/> is how far it's scrolled, from its top
    /// down, at its top or its end as this starts and as it ends, and <paramref name="step"/> one of its steps in the
    /// window's pixels.
    /// </summary>
    void CheckScrolls(std::pair<float, float> at, float step, const std::function<int32_t()>& offset);

    /// <summary>A point of the 'MECH BAY's first row, from the row's own left and top.</summary>
    std::pair<int32_t, int32_t> OnFirstRow(int32_t x, int32_t y);
}
