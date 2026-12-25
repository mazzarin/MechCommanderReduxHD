#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "ObjectCopy.h"
#include "PlaceObjectTool.h"

/// <summary>
/// Port-only (Redux HD): the tool that puts a copy (Paste's and Duplicate's) on the map. Its pieces follow the pointer,
/// green where they fit and red where they don't; a click puts them all down, or none when one doesn't fit.
/// </summary>
class PasteTool : public PlaceObjectTool
{
public:
    /// <summary>
    /// A tool pasting <paramref name="copy"/> on <paramref name="map"/>, its action named <paramref name="name"/>.
    /// </summary>
    PasteTool(EditorMap& map, std::shared_ptr<const ObjectCopy> copy, const CString& name);
    ~PasteTool() override = default;

    /// <summary>Starts a <see cref="GroupAction"/>.</summary>
    /// <returns>true.</returns>
    bool begin(EditorMap& map) override;
    /// <summary>Puts the pieces down, once for a press.</summary>
    /// <returns>Whether it did.</returns>
    bool apply(EditorMap& map, int32_t x, int32_t y, ToolKeys keys) override;
    /// <summary>
    /// Whether all the pieces fit with the pointer at (<paramref name="x"/>, <paramref name="y"/>); at a press, the error
    /// box says why not.
    /// </summary>
    bool canApply(EditorMap& map, int32_t x, int32_t y, ToolKeys keys) override;
    /// <summary>Draws each piece where it would go, green or red.</summary>
    /// <returns>true.</returns>
    bool drawOnMap(EditorMap& map, const POINT& position, const ToolCanvas& canvas) override;

    /// <summary>What the map maker is told of the units put down whose orders were cleared; empty for none.</summary>
    CString clearedOrdersText() const;

private:
    /// <summary>Why a piece can't go where it is.</summary>
    enum class Refusal
    {
        None,
        /// <summary>A single-player map has no such side.</summary>
        Side,
        /// <summary>The map would have too many units, turrets or drop zones.</summary>
        Units,
        Turrets,
        DropZones,
        /// <summary>Off the map, or too near its edge.</summary>
        Edge,
        /// <summary>The terrain, or what is painted on it.</summary>
        Ground,
        /// <summary>Another object.</summary>
        Taken,
        /// <summary>Its tile would have too many objects.</summary>
        FullTile,
    };

    /// <summary>
    /// How far the pieces go from where they were copied, in cells, for the pointer at view position
    /// (<paramref name="x"/>, <paramref name="y"/>). With a gate among them, in whole tiles: a gate stands in its tile's
    /// middle.
    /// </summary>
    /// <returns>Whether the pointer is on the map.</returns>
    bool offsetAt(EditorMap& map, int32_t x, int32_t y, POINT& offset) const;
    /// <summary>Why each piece can't go <paramref name="offset"/> cells from where it was copied.</summary>
    std::vector<Refusal> refusalsAt(EditorMap& map, const POINT& offset) const;
    /// <summary>What the map as a whole refuses of <paramref name="piece"/>, wherever it goes.</summary>
    Refusal mapRefusal(EditorMap& map, const EditorObject& piece) const;
    /// <summary>The error box's sentence for <paramref name="piece"/>.</summary>
    static CString refusalText(EditorMap& map, const EditorObject& piece, Refusal refusal);
    /// <summary>The number of pieces of which <paramref name="test"/> is true.</summary>
    template <typename Test> int32_t countPieces(Test test) const;

    std::shared_ptr<const ObjectCopy> _copy;
    CString _name;
    /// <summary>The pieces where they were copied; none when the map's library lacks one.</summary>
    std::optional<CopiedGroup> _pieces;
    /// <summary>The cell of the piece nearest the pieces' middle, which goes under the pointer.</summary>
    POINT _anchor = {};
    /// <summary>A gate is among the pieces.</summary>
    bool _byTile = false;
    /// <summary>The units put down whose orders were cleared.</summary>
    std::vector<uint32_t> _unitsWithoutOrders;
};
