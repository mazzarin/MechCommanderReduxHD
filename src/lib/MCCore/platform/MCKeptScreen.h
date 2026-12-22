#pragma once

#include "platform/MCRenderer.h"

/// <summary>What the kept screens did since the start (the tests' and the measurements').</summary>
struct MCKeptScreenCounts
{
    /// <summary>Screens drawn with nothing, part, or all of what their draws cover drawn again.</summary>
    int64_t Same = 0;
    int64_t Part = 0;
    int64_t Whole = 0;
    /// <summary>
    /// Screens drawn as they came, from a draw that couldn't wait on (the last such: <c>Why</c>): what was held back made
    /// first.
    /// </summary>
    int64_t Settled = 0;
    std::string_view Why;
    /// <summary>Screens that took the op tables' last row (their last see-through draws may be mapped for good), unchecked.</summary>
    int64_t OutOfOps = 0;
    /// <summary>The draws held back, and those made (in whole or in part).</summary>
    int64_t Held = 0;
    int64_t Made = 0;
    /// <summary>The Same, Part and Whole screens' pixels, and those drawn again.</summary>
    int64_t Pixels = 0;
    int64_t Drawn = 0;
    /// <summary>
    /// Screens checked against one drawn as it came (<see cref="MCKeptScreen::CheckEveryFrame"/>), how many differed, and
    /// the first that did.
    /// </summary>
    int64_t Checked = 0;
    int64_t Different = 0;
    std::string First;
};

/// <summary>
/// Port-only (Redux HD; the software renderer): the screen (the 1998 panels over the battle, its key showing the world)
/// kept from frame to frame, only what changed on it drawn again, as the hardware renderer keeps its surfaces
/// (MCVulkanRenderer::PlanKept). While one lives, the draws onto the screen are held back, with copies of what they read;
/// each of the screen's cells (<see cref="MCChangedCells"/>'s) gets a hash of the draws over it, in order. At its end the
/// cells whose hash isn't the last frame's are drawn again, and only they are marked as changed, so the window's picture
/// is composited only there too (MCFrameComposer).
/// </summary>
/// <remarks>
/// <para>A cell's pixels follow from its draws alone once one of them fills it (the view's wipe to the key, every
/// frame): the draws and what they read the same as last frame's, so are its pixels. A cell nothing filled is drawn on as
/// it lies, every frame, and one drawn on since the last frame's end (a cursor, static) is drawn again.</para>
/// <para>Draws that can be cut to a box (fills, copies, shapes, letters, straight lines, rows) are made only where the
/// screen changed; one that can't is made whole, and what it covers is drawn again with it.</para>
/// <para>What a held draw reads is copied, but for the shape and font tables: they're registered data, known by their
/// stamp (<see cref="MCDataBlock::Stamp"/>), and what was held back is made before they change or go
/// (<see cref="BeforeChange"/>). A draw that can't be held (a texture's polygons, an unregistered table) and a read of the
/// screen itself (<see cref="BeforeRead"/>) end the holding back: the rest of the frame's draws are made as they come, and
/// the next frame's screen is drawn whole.</para>
/// <para>The op tables live on with the pixels whose ops name them (<see cref="NextFrame"/>). The game thread's
/// alone.</para>
/// </remarks>
class MCKeptScreen
{
public:
    /// <summary>
    /// Holds back the draws onto <paramref name="screen"/> until it ends; does nothing for none, a view, a screen the GPU
    /// draws, or one whose changes aren't followed (<see cref="MCRenderer::WatchChanges"/>). One at a time.
    /// </summary>
    explicit MCKeptScreen(const std::shared_ptr<MCWindow>& screen);

    /// <summary>Draws what changed.</summary>
    ~MCKeptScreen();

    MCKeptScreen(const MCKeptScreen&) = delete;
    MCKeptScreen& operator=(const MCKeptScreen&) = delete;

    /// <summary>
    /// A frame starts: the op tables start anew with it, but where the last frame's screen was kept.
    /// </summary>
    static void NextFrame();

    /// <summary>The renderer that holds back a draw into <paramref name="window"/> (MCRenderer::For), if one does.</summary>
    static MCOptionalRef<MCRenderer> Taking(const MCWindow& window);

    /// <summary>Data a held draw may read is about to change: they're made now.</summary>
    static void BeforeChange();

    /// <summary>
    /// The registered data in the <paramref name="size"/> bytes at <paramref name="begin"/> changes or goes: the held
    /// draws are made now if any reads it (colour tables are copied, so a table's change waits on nothing).
    /// </summary>
    static void BeforeChange(MCAddressKey begin, size_t size);

    /// <summary><paramref name="bytes"/> are about to be read: held draws are made first when they're the screen's pixels.</summary>
    static void BeforeRead(std::span<const uint8_t> bytes);

    /// <summary>The next screen is drawn whole (what its pixels were made with is no longer known).</summary>
    static void Forget();

    static const MCKeptScreenCounts& Counts();

    /// <summary>
    /// For the tests (on in all of them, MCTest.cpp): each draw also made as it comes, on a copy of the screen as it was,
    /// and each screen compared with it, pixels and ops.
    /// </summary>
    static void CheckEveryFrame(bool on);

private:
    /// <summary>Whether this one holds back the draws.</summary>
    bool _Holding = false;
};
