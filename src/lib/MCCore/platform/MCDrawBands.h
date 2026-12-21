#pragma once

#include "platform/MCRenderer.h"

/// <summary>
/// Port-only (SPEC-draw-threads.md, the software renderer's half): a battle's sprites drawn into the world surface in
/// bands of rows, on the game's thread and its helpers together (<see cref="MCWorkers::Shared"/>), the same pixels as
/// one thread draws. While one lives, the software renderer's draws into its target that a band can take a part of
/// (run-length shapes, shape transforms and sprites, fills and rows of pixels) are recorded with what they read; at its
/// end, and before any other draw that writes or reads the target, what was recorded is drawn: each band draws every
/// recorded draw's rows within it, in order, so each pixel sees the draws that cover it in the order they were made. The
/// rest is drawn as it comes, on the game's thread.
/// </summary>
/// <remarks>
/// <para>Only where the draw splits: the software renderer draws the target (not a frame surface the GPU draws), it has
/// no op plane (its pixels' values are all a draw reads and writes), the game's thread has helpers
/// (<see cref="MCWorkers::HelpersFor"/>: none on a machine of three threads or fewer), and <c>MC_DRAW_ONE_THREAD</c>
/// isn't set (the measurements' one-thread draw).</para>
/// <para>What a recorded draw reads stays as it was until it's drawn: the shape tables it points at (registered data,
/// drawn before it changes or goes: <see cref="BeforeChange"/>, <see cref="DataChanged"/>; a shape from a table that
/// isn't registered is drawn as it comes), the alpha table (<see cref="BeforeChange"/>), and copies of the rest (a
/// colour table, a shape transform's filled picture, a sprite's pixels, a row's pixels). A fast shape is drawn as it
/// comes (one clipped on the left can run past the pane's right edge, into the next row).</para>
/// <para>Threads: the game's thread makes, records and ends it; the bands run on the helpers while it waits in
/// <see cref="MCWorkers::Run"/>, taking part.</para>
/// </remarks>
class MCDrawBands
{
public:
    /// <summary>
    /// Records the software renderer's draws into <paramref name="target"/> (a picture, not a view) that split by rows,
    /// until it ends; nothing when the draw doesn't split there (see the class). One at a time.
    /// </summary>
    explicit MCDrawBands(const std::shared_ptr<MCWindow>& target);

    /// <summary>Draws what was recorded, in bands.</summary>
    ~MCDrawBands();

    MCDrawBands(const MCDrawBands&) = delete;
    MCDrawBands& operator=(const MCDrawBands&) = delete;

    /// <summary>
    /// The renderer a software draw into <paramref name="window"/> goes to while one records (MCRenderer::For): the
    /// recorder, which records it or draws it on the software renderer as it comes (what was recorded drawn first when it
    /// writes or reads the target); none while none records.
    /// </summary>
    static MCRenderer* Taking(const MCWindow& window);

    /// <summary>
    /// Data a draw may read changed or went (AlphaTable remade, a registered block changed in place or let go): while one
    /// records, what was recorded is drawn now, before a freed block's memory is used again. A writer that changes data
    /// in place calls <see cref="BeforeChange"/> first, so the draws recorded before it read the data as it was.
    /// </summary>
    static void DataChanged();

    /// <summary>
    /// Data a recorded draw may read (a shape table, the alpha table) is about to change in place: while one records,
    /// what was recorded is drawn first (counted, <see cref="MCCounts::Changed"/>, and logged once).
    /// </summary>
    static void BeforeChange();

    /// <summary>
    /// <paramref name="bytes"/> are about to be read directly, not by a draw (a front end reading a pane's pixels): while
    /// one records, what was recorded is drawn first when they lie in its target's pixels (counted,
    /// <see cref="MCCounts::Reads"/>).
    /// </summary>
    static void BeforeRead(std::span<const uint8_t> bytes);

    /// <summary>The kinds of draw a recorder sees, for its counts.</summary>
    enum class MCKind : uint8_t
    {
        Clear,
        Hash,
        Translate,
        Copy,
        AlphaBlit,
        ShapeBlit,
        Write,
        Noise,
        Pixel,
        Shape,
        FastShape,
        Tile,
        Polygon,
        MapQuad,
        Line,
        Ellipse,
        StatusBar,
        Glyph,
        Other,
        Count
    };

    /// <summary>What the recorders did since <see cref="ResetCounts"/> (the tests' and the measurements').</summary>
    struct MCCounts
    {
        /// <summary>Recorders that recorded (the draw split there).</summary>
        uint64_t Recorders = 0;
        /// <summary>Draws into the target recorded, and drawn as they came (they don't split), by kind.</summary>
        std::array<uint64_t, static_cast<size_t>(MCKind::Count)> Recorded{};
        std::array<uint64_t, static_cast<size_t>(MCKind::Count)> Drawn{};
        /// <summary>Draws into other pictures, drawn as they came, by kind.</summary>
        std::array<uint64_t, static_cast<size_t>(MCKind::Count)> Elsewhere{};
        /// <summary>Draws into other pictures, and direct reads, that read the target (what was recorded drawn first).</summary>
        uint64_t Reads = 0;
        /// <summary>
        /// Times data a draw may read changed or went while one recorded (<see cref="BeforeChange"/>,
        /// <see cref="DataChanged"/>).
        /// </summary>
        uint64_t Changed = 0;
        /// <summary>Times what was recorded was drawn in bands, and the bands drawn in all.</summary>
        uint64_t Runs = 0;
        uint64_t Bands = 0;
        /// <summary>Runs whose draw threw (logged; the rest of their draws left undrawn).</summary>
        uint64_t Failed = 0;
        /// <summary>With <see cref="CheckBands"/>: runs whose bands were compared with the one thread's draw, and those that differed.</summary>
        uint64_t Checked = 0;
        uint64_t Differed = 0;
    };

    static const MCCounts& Counts();
    static void ResetCounts();

    /// <summary>The name of <paramref name="kind"/> (its renderer call's).</summary>
    static std::string_view KindName(MCKind kind);

    /// <summary>
    /// Port-only, for the tests: when set, each draw is also drawn as it comes on one thread, and each run of bands draws
    /// into a copy of the target as it was before the run, compared with the target byte for byte
    /// (<see cref="MCCounts::Checked"/>, <see cref="MCCounts::Differed"/>), the first difference logged.
    /// </summary>
    static void CheckBands(bool on);

    /// <summary>
    /// Port-only, for the tests: the next run throws in its first band, as a band's draw that failed would
    /// (<see cref="MCCounts::Failed"/>).
    /// </summary>
    static void FailNextRun();

    /// <summary>
    /// Port-only, for the tests: every run is split into <paramref name="bands"/> bands (at most a row each), and a
    /// recorder records with no helpers or <c>MC_DRAW_ONE_THREAD</c> set too; 0 goes back to the bands the helpers suit
    /// (<see cref="BandsFor"/>).
    /// </summary>
    static void SetBands(size_t bands);

    /// <summary>
    /// The bands a run on <paramref name="rows"/> rows is split into for <paramref name="threads"/> threads (the helpers
    /// and the game's): a few a thread, so a thread with a band of light draws takes another, each at least
    /// <see cref="LeastBandRows"/> rows.
    /// </summary>
    static size_t BandsFor(int32_t rows, size_t threads);

    static constexpr size_t BandsAThread = 4;
    static constexpr int32_t LeastBandRows = 16;

private:
    /// <summary>Whether this one records (the draw split there).</summary>
    bool _Recording = false;
};
