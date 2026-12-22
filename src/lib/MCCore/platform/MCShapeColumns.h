#pragma once
#include "platform/MCRenderer.h"

/// <summary>
/// Port-only (Redux HD; the software renderer): the columns each run-length shape writes and where its rows start, walked
/// from its rows the first time it's drawn and kept while its bytes stay as registered (MCRenderer::RegisterData, as the
/// hardware renderer keeps the pictures it makes of them), so a draw that saves or marks what it covers doesn't walk the
/// shape twice, and one cut to some of its rows doesn't step over those above. The game thread's alone.
/// </summary>
class MCShapeColumns
{
public:
    static MCShapeColumns& Instance();
    /// <summary>PROBE: the bytes the rows' starts took so far.</summary>
    static inline int64_t ProbeBytes = 0;

    /// <summary>
    /// The box <paramref name="command"/> writes: its rows, and the columns any row of the whole shape writes, cut to the
    /// command's (so never less than <see cref="MCShapeReach"/>, and as much for a shape drawn whole). A shape outside
    /// every registered block, or whose rows run past its data, is walked each time, the drawn rows alone.
    /// </summary>
    MCRect Reach(const MCShapeCommand& command);

    /// <summary>
    /// Where each row of <paramref name="command"/>'s shape starts, in bytes from its first, for as long as its bytes stay
    /// as they are (until <see cref="Forget"/>); none where <see cref="Reach"/> hasn't walked it whole, or the command's
    /// table ends before its last row.
    /// </summary>
    std::span<const uint32_t> RowStarts(const MCShapeCommand& command) const;

    /// <summary>The <paramref name="size"/> bytes from <paramref name="begin"/> changed or went: their shapes are walked again.</summary>
    void Forget(MCAddressKey begin, size_t size);

    /// <summary>How many shapes were walked whole so far.</summary>
    int64_t Walked() const { return _Walked; }

private:
    /// <summary>What is known of a shape.</summary>
    enum class Known : uint8_t
    {
        Nothing,
        /// <summary>Its columns.</summary>
        Columns,
        /// <summary>That its rows can't all be walked.</summary>
        Broken
    };

    /// <summary>
    /// A shape's columns, first and last, from the one its rows start at (last before first: it writes none), and where
    /// each row starts.
    /// </summary>
    struct Shape
    {
        Known State = Known::Nothing;
        int32_t Rows = 0;
        int32_t First = 0;
        int32_t Last = -1;
        std::vector<uint32_t> RowStarts;
    };

    /// <summary>A shape table's shapes, by number, and its bytes (to the end of its block).</summary>
    struct Table
    {
        size_t Bytes = 0;
        std::vector<Shape> Shapes;
    };

    /// <summary>Walks every row of shape <paramref name="shapeNum"/> of <paramref name="table"/>.</summary>
    static Shape Walk(std::span<const uint8_t> table, int32_t shapeNum);

    /// <summary>The tables drawn from, by where they start.</summary>
    std::unordered_map<MCAddressKey, Table> _Tables;
    /// <summary>The lowest table's start and the end of the highest's bytes (of any kept since there were none).</summary>
    MCAddressKey _Lowest;
    MCAddressKey _Highest;
    int64_t _Walked = 0;
};
