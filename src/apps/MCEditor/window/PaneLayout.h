#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD): where the panes of the editor's window are round the map on the systems without MFC, whose docking
// does it on Windows: each at a side of the map, beside or under the others there. Sizes are in points. No window here.

/// <summary>The sides, in the order their room is taken: the columns are as high as the window, the rows between them.</summary>
enum class PaneSide : int32_t
{
    Left,
    Right,
    Top,
    Bottom,
};

inline constexpr size_t PANE_SIDES = 4;

/// <summary>Whether the panes of <paramref name="side"/> are a column, one under the other.</summary>
constexpr bool isColumn(PaneSide side)
{
    return side == PaneSide::Left || side == PaneSide::Right;
}

struct PaneRect
{
    float left = 0.0f;
    float top = 0.0f;
    float width = 0.0f;
    float height = 0.0f;

    bool operator==(const PaneRect&) const = default;
    bool contains(float x, float y) const { return x >= left && x < left + width && y >= top && y < top + height; }
};

class PaneLayout
{
public:
    /// <summary>The panes, by their elements.</summary>
    static constexpr std::string_view TACTICAL = "tactical";
    static constexpr std::string_view FEATURES = "features";
    static constexpr std::string_view PROBLEMS = "problems";

    /// <summary>The most a side or a pane can be kept as.</summary>
    static constexpr int32_t LARGEST = 8192;

    /// <summary>A pane, and how much of its column's height or its row's width it has; the last shown has the rest.</summary>
    struct Pane
    {
        std::string id;
        int32_t length = 0;

        bool operator==(const Pane&) const = default;
    };

    /// <summary>A side's panes, from the top or the left, and how wide the column or high the row is.</summary>
    struct Side
    {
        int32_t breadth = 0;
        std::vector<Pane> panes;

        bool operator==(const Side&) const = default;
    };

    using Sides = std::array<Side, PANE_SIDES>;

    /// <summary>The room there is for the map and the panes, and which panes show.</summary>
    struct Room
    {
        float width = 0.0f;
        float height = 0.0f;
        std::vector<std::string> shown;
    };

    /// <summary>The edge between a side and the map, or between the pane <c>before</c> and the next one, to drag.</summary>
    struct Divider
    {
        PaneSide side = PaneSide::Left;
        std::string before;

        bool operator==(const Divider&) const = default;
        /// <summary>Whether it moves left and right.</summary>
        bool isMovedAcross() const { return isColumn(side) == before.empty(); }
    };

    struct PlacedPane
    {
        std::string id;
        PaneRect rect;

        bool operator==(const PlacedPane&) const = default;
    };

    /// <summary>An edge: where it begins, without a width.</summary>
    struct PlacedDivider
    {
        Divider divider;
        PaneRect line;

        bool operator==(const PlacedDivider&) const = default;
    };

    /// <summary>Where everything is.</summary>
    struct Placed
    {
        PaneRect map;
        std::vector<PlacedPane> panes;
        std::vector<PlacedDivider> dividers;

        bool operator==(const Placed&) const = default;
        /// <summary>Where the pane <paramref name="id"/> is; none for one that doesn't show.</summary>
        std::optional<PaneRect> rectOf(std::string_view id) const;
    };

    /// <summary>Where a pane goes: its side, and its place among the others there.</summary>
    struct Spot
    {
        PaneSide side = PaneSide::Left;
        size_t index = 0;

        bool operator==(const Spot&) const = default;
    };

    /// <summary>As Windows' editor starts: the tactical map over Map Features at the right, Problems under the map.</summary>
    PaneLayout();
    /// <summary>The places kept in <paramref name="sides"/>; none unless each pane is there once, with a size.</summary>
    static std::optional<PaneLayout> of(Sides sides);

    const Sides& sides() const { return _sides; }
    bool operator==(const PaneLayout&) const = default;

    /// <summary>Where the map, the panes and the edges are in <paramref name="room"/>. The map keeps some of it.</summary>
    Placed placed(const Room& room) const;
    /// <summary>The same with the edge <paramref name="divider"/> dragged <paramref name="by"/> points right or down.</summary>
    PaneLayout resized(const Room& room, const Divider& divider, float by) const;
    /// <summary>
    /// Where the pane <paramref name="id"/> goes when it's dropped at a point: before or after the pane there, or to the
    /// side of the map that is near. None over itself and the map's middle.
    /// </summary>
    std::optional<Spot> spotAt(const Room& room, std::string_view id, float x, float y) const;
    /// <summary>The same with it there: a side's first takes its own size, another the room of the pane beside it.</summary>
    PaneLayout moved(const Room& room, std::string_view id, const Spot& spot) const;

private:
    explicit PaneLayout(Sides sides) : _sides(std::move(sides)) {}

    Side& side(PaneSide side) { return _sides[static_cast<size_t>(side)]; }
    const Side& side(PaneSide side) const { return _sides[static_cast<size_t>(side)]; }
    /// <summary>The side as it shows in <paramref name="room"/>: each shown pane with the length it has there.</summary>
    std::vector<Pane> shownOf(PaneSide side, const Placed& placed) const;
    /// <summary>Keeps the lengths <paramref name="panes"/> have.</summary>
    void keepLengths(PaneSide side, const std::vector<Pane>& panes);

    Sides _sides;
};
