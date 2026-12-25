#include "stdafx.h"
#include "MapPicture.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "MapPictureGround.h"
#include "ObjectLibrary.h"
#include "PictureCanvas.h"
#include "TileLibrary.h"

#include <cmath>
#include <format>
#include <ranges>

namespace raster = MCMapPictureRaster;
using raster::MCPoint;
using raster::MCRgb;

namespace
{
    /// <summary>The longest side of the map in the picture, and a cell's least and most pixels a side.</summary>
    constexpr int32_t MAP_PIXELS_MOST = 1640;
    constexpr int32_t CELL_PIXELS_LEAST = 2;
    constexpr int32_t CELL_PIXELS_MOST = 24;
    /// <summary>The cells' numbers go in the margins at the left and top, and what the colors mean under the map.</summary>
    constexpr int32_t MARGIN = 32;
    constexpr int32_t MARGIN_END = 12;
    constexpr int32_t LEGEND_LINE = 18;
    constexpr int32_t LEGEND_GAP = 18;
    constexpr int32_t LEGEND_MARK = 5;
    /// <summary>How far apart the grid's lines are at least, in pixels, and the cells they may be apart.</summary>
    constexpr int32_t GRID_PIXELS_LEAST = 40;
    constexpr std::array<int32_t, 7> GRID_STEPS = {2, 5, 10, 20, 50, 100, 200};
    constexpr double GRID_SHARE = 0.22;
    constexpr double OFF_LIMITS_SHARE = 0.55;

    /// <summary>The sides' colors, by MCMapSide.</summary>
    constexpr std::array<MCRgb, 4> SIDE_COLORS = {{{206, 202, 192}, {222, 74, 58}, {72, 136, 232}, {232, 184, 56}}};
    constexpr MCRgb TREE_COLOR = {34, 58, 32};
    constexpr MCRgb OBJECTIVE_COLOR = {250, 240, 120};
    /// <summary>What stands on the map with no part in the mission.</summary>
    constexpr MCRgb SCENERY_COLOR = {150, 142, 128};

    constexpr int32_t FOOTPRINT_SIDE = 8;
    constexpr int32_t FOOTPRINT_CENTRE = 4;
    /// <summary>The game's metres in a cell: 128 world units a tile's third, 5.01 a metre.</summary>
    constexpr double METRES_PER_CELL = 128.0 / 3.0 / 5.01;
    /// <summary>The sizes of the marks, in cells, and at least in pixels.</summary>
    constexpr double UNIT_RADIUS = 0.9;
    constexpr double UNIT_RADIUS_LEAST = 5.0;
    constexpr double ZONE_RADIUS = 2.0;
    constexpr double ZONE_RADIUS_LEAST = 8.0;
    constexpr double TREE_RADIUS = 0.55;
    constexpr double TREE_RADIUS_LEAST = 1.3;
    constexpr double MARKER_RADIUS = 4.0;
    /// <summary>A building of the mission's is at least this wide, so its color shows.</summary>
    constexpr double BUILDING_RADIUS_LEAST = 4.0;
    /// <summary>Cells at least this big have their buildings outlined, and the names of what has no part in the mission.</summary>
    constexpr int32_t OUTLINE_CELL = 4;
    constexpr int32_t ALL_NAMES_CELL = 10;
    class MapPainter
    {
    public:
        MapPainter(EditorMap& map, const MCMissionSource& mission, const CellArea& area,
                   const std::vector<bool>& offLimits, const PictureFont& font)
            : _map(map)
            , _mission(mission)
            , _area(area)
            , _offLimits(offLimits)
            , _canvas(font)
            , _cols(area.right - area.left + 1)
            , _rows(area.bottom - area.top + 1)
            , _cell((std::clamp)(MAP_PIXELS_MOST / (std::max)(_cols, _rows), CELL_PIXELS_LEAST, CELL_PIXELS_MOST))
            , _frame{MARGIN, MARGIN, MARGIN + _cols * _cell, MARGIN + _rows * _cell}
        {
            layLegend();
            _canvas.start((std::max)(_frame.right + MARGIN_END, _legendWidth),
                          _frame.bottom + MARGIN_END + (_legendLines * LEGEND_LINE), _frame);
        }

        MapPicture paint()
        {
            paintGround();
            darkenOffLimits();
            paintScenery();
            paintGrid();
            paintObjectives();
            paintPaths();
            paintZones();
            paintSmallBuildings();
            paintUnits();
            nameThings();
            _leftOut = _names.write(_canvas);
            paintLegend();
            return finished();
        }

    private:
        double x(double col) const { return _frame.left + (col - _area.left) * _cell; }
        double y(double row) const { return _frame.top + (row - _area.top) * _cell; }
        /// <summary>The middle of a cell in the picture.</summary>
        MCPoint middle(const MCMapCell& cell) const { return {x(cell.Col + 0.5), y(cell.Row + 0.5)}; }

        // The ground.

        void paintGround()
        {
            for (int32_t row = _area.top / MAP_CELLS_PER_TILE; row <= _area.bottom / MAP_CELLS_PER_TILE; row++)
            {
                for (int32_t col = _area.left / MAP_CELLS_PER_TILE; col <= _area.right / MAP_CELLS_PER_TILE; col++)
                {
                    const auto left = static_cast<int32_t>(x(col * MAP_CELLS_PER_TILE));
                    const auto top = static_cast<int32_t>(y(row * MAP_CELLS_PER_TILE));
                    paintGroundTile(
                        _canvas.image(), _map,
                        {.col = col, .row = row, .left = left, .top = top, .size = _cell * MAP_CELLS_PER_TILE}, _frame);
                }
            }
        }

        bool isOffLimits(int32_t col, int32_t row) const
        {
            const auto place = static_cast<size_t>(row) * static_cast<size_t>(_map.maxRow * MAP_CELLS_PER_TILE) +
                               static_cast<size_t>(col);
            return place < _offLimits.size() && _offLimits[place];
        }

        void darkenOffLimits()
        {
            for (int32_t py = _frame.top; py < _frame.bottom; py++)
            {
                for (int32_t px = _frame.left; px < _frame.right; px++)
                {
                    if (isOffLimits(_area.left + (px - _frame.left) / _cell, _area.top + (py - _frame.top) / _cell))
                    {
                        _canvas.set(px, py, PICTURE_PAPER, OFF_LIMITS_SHARE);
                    }
                }
            }
        }

        // What stands on it.

        void paintScenery()
        {
            // Which object each cell of the area is part of, from 1: the picture's outlines go between two.
            std::vector<int32_t> owners(static_cast<size_t>(_cols) * static_cast<size_t>(_rows), 0);
            std::vector<MCRgb> colors = {{}};
            const auto ownerAt = [&](int32_t col, int32_t row)
            {
                return _area.contains(col, row)
                           ? owners[static_cast<size_t>(row - _area.top) * static_cast<size_t>(_cols) +
                                    static_cast<size_t>(col - _area.left)]
                           : 0;
            };

            for (const EditorObject* object : _map.objects)
            {
                if (isAreaFlag(object->id))
                {
                    continue;
                }

                if (isSingleTree(*object))
                {
                    _canvas.disc(middle({.Col = object->cellCol, .Row = object->cellRow}),
                                 (std::max)(TREE_RADIUS * _cell, TREE_RADIUS_LEAST), TREE_COLOR, 0.9);
                    continue;
                }

                colors.push_back(isOfMission(*object) ? sideColor(object->side) : SCENERY_COLOR);

                for (const MCMapCell& cell : cellsOf(*object))
                {
                    if (_area.contains(cell.Col, cell.Row))
                    {
                        owners[static_cast<size_t>(cell.Row - _area.top) * static_cast<size_t>(_cols) +
                               static_cast<size_t>(cell.Col - _area.left)] = static_cast<int32_t>(colors.size()) - 1;
                    }
                }
            }

            for (int32_t py = _frame.top; py < _frame.bottom; py++)
            {
                for (int32_t px = _frame.left; px < _frame.right; px++)
                {
                    const int32_t col = _area.left + (px - _frame.left) / _cell;
                    const int32_t row = _area.top + (py - _frame.top) / _cell;
                    const int32_t owner = ownerAt(col, row);

                    if (owner == 0)
                    {
                        continue;
                    }

                    const int32_t inCol = (px - _frame.left) % _cell;
                    const int32_t inRow = (py - _frame.top) % _cell;
                    const bool isEdge =
                        _cell >= OUTLINE_CELL && ((inCol == 0 && ownerAt(col - 1, row) != owner) ||
                                                  (inCol == _cell - 1 && ownerAt(col + 1, row) != owner) ||
                                                  (inRow == 0 && ownerAt(col, row - 1) != owner) ||
                                                  (inRow == _cell - 1 && ownerAt(col, row + 1) != owner));
                    _canvas.set(px, py, isEdge ? PICTURE_INK : colors[static_cast<size_t>(owner)], isEdge ? 0.85 : 1.0);
                }
            }
        }

        static std::vector<MCMapCell> cellsOf(const EditorObject& object)
        {
            const uint64_t footprint = frameFootprint(objectFrame(object.id));
            std::vector<MCMapCell> cells = {{.Col = object.cellCol, .Row = object.cellRow}};

            for (int32_t bit = 0; bit < FOOTPRINT_SIDE * FOOTPRINT_SIDE; bit++)
            {
                if ((footprint >> bit & 1) != 0)
                {
                    cells.push_back({.Col = object.cellCol + bit % FOOTPRINT_SIDE - FOOTPRINT_CENTRE,
                                     .Row = object.cellRow + bit / FOOTPRINT_SIDE - FOOTPRINT_CENTRE});
                }
            }

            return cells;
        }

        bool isOfMission(const EditorObject& object) const
        {
            return std::ranges::any_of(_mission.Buildings,
                                       [&object](const MCMissionBuilding& building) { return isAt(building, object); });
        }

        static bool isAt(const MCMissionBuilding& building, const EditorObject& object)
        {
            return building.At.Col == object.cellCol && building.At.Row == object.cellRow && !isAreaFlag(object.id);
        }

        static const MCRgb& sideColor(int32_t side)
        {
            return SIDE_COLORS[side >= 0 && side < static_cast<int32_t>(SIDE_COLORS.size()) ? static_cast<size_t>(side)
                                                                                            : 0];
        }

        /// <summary>The color of a team's zones: the mission's first team is side 2.</summary>
        static const MCRgb& teamColor(size_t team)
        {
            return sideColor(team == 0 ? MCMapSide::Team1 : MCMapSide::Team2);
        }

        // The mission.

        /// <summary>Where the building or unit called <paramref name="name"/> is.</summary>
        std::optional<MCMapCell> placeOf(std::string_view name) const
        {
            if (const auto building = _mission.FindBuilding(name); building.has_value())
            {
                return building->get().At;
            }

            const auto unit = _mission.FindUnit(name);
            return unit.has_value() ? std::optional(unit->get().At) : std::nullopt;
        }

        void paintObjectives()
        {
            constexpr double RING_WIDTH = 2.0;

            for (const std::vector<MCMissionObjective>& objectives : _mission.Objectives)
            {
                for (const MCMissionObjective& objective : objectives)
                {
                    if (objective.At.has_value())
                    {
                        const double radius = objective.Radius / METRES_PER_CELL * _cell;
                        _canvas.disc(middle(*objective.At), radius, OBJECTIVE_COLOR, 0.12);
                        _canvas.ring(middle(*objective.At), radius, RING_WIDTH + 2, PICTURE_INK, 0.6);
                        _canvas.ring(middle(*objective.At), radius, RING_WIDTH, OBJECTIVE_COLOR);
                    }

                    // What an objective is about has a ring of its color.
                    for (const std::string& target : objective.Targets)
                    {
                        if (const std::optional<MCMapCell> at = placeOf(target); at.has_value())
                        {
                            const double radius = (std::max)(ZONE_RADIUS * 1.5 * _cell, ZONE_RADIUS_LEAST + 3);
                            _canvas.ring(middle(*at), radius, RING_WIDTH + 2, PICTURE_INK, 0.6);
                            _canvas.ring(middle(*at), radius, RING_WIDTH, OBJECTIVE_COLOR);
                        }
                    }
                }
            }

            for (const MCMapCell& marker : _mission.Markers)
            {
                _canvas.disc(middle(marker), MARKER_RADIUS + 1, PICTURE_INK);
                _canvas.disc(middle(marker), MARKER_RADIUS, OBJECTIVE_COLOR);
            }
        }

        void paintPaths()
        {
            constexpr double PATH_WIDTH = 1.6;
            constexpr double POINT_RADIUS = 2.6;
            constexpr double CONTROL_WIDTH = 1.0;

            for (const MCMissionBuilding& building : _mission.Buildings)
            {
                for (const std::string& name : building.Controls)
                {
                    if (const std::optional<MCMapCell> to = placeOf(name); to.has_value())
                    {
                        _canvas.line(middle(building.At), middle(*to), CONTROL_WIDTH + 1, PICTURE_INK, 0.5);
                        _canvas.line(middle(building.At), middle(*to), CONTROL_WIDTH, PICTURE_TEXT, 0.8);
                    }
                }
            }

            for (const MCMissionUnitSource& unit : _mission.Units)
            {
                MCPoint from = middle(unit.At);

                for (const MCMapCell& cell : unit.Orders.Path)
                {
                    const MCPoint to = middle(cell);
                    _canvas.line(from, to, PATH_WIDTH + 2, PICTURE_INK, 0.5);
                    _canvas.line(from, to, PATH_WIDTH, sideColor(unit.Side));
                    from = to;
                }

                for (const MCMapCell& cell : unit.Orders.Path)
                {
                    _canvas.disc(middle(cell), POINT_RADIUS + 1, PICTURE_INK);
                    _canvas.disc(middle(cell), POINT_RADIUS, sideColor(unit.Side));
                }
            }
        }

        void paintZones()
        {
            for (size_t team = 0; team < _mission.DropZones.size(); team++)
            {
                for (const MCMapCell& zone : _mission.DropZones[team])
                {
                    const double radius = (std::max)(ZONE_RADIUS * _cell, ZONE_RADIUS_LEAST);
                    _canvas.zone(middle(zone), radius, teamColor(team));
                    _names.take(PictureCanvas::around(middle(zone), radius));
                }
            }
        }

        double unitRadius() const { return (std::max)(UNIT_RADIUS * _cell, UNIT_RADIUS_LEAST); }

        /// <summary>The mission's buildings that are too small on the picture for their color to show.</summary>
        void paintSmallBuildings()
        {
            for (const EditorObject* object : _map.objects)
            {
                if (isOfMission(*object) && isSmall(*object))
                {
                    const MCPoint at = middle({.Col = object->cellCol, .Row = object->cellRow});
                    _canvas.square(at, BUILDING_RADIUS_LEAST + 1, PICTURE_INK);
                    _canvas.square(at, BUILDING_RADIUS_LEAST, sideColor(object->side));
                    _names.take(PictureCanvas::around(at, BUILDING_RADIUS_LEAST));
                }
            }
        }

        bool isSmall(const EditorObject& object) const
        {
            const auto cells = static_cast<double>(cellsOf(object).size());
            return cells * _cell * _cell < 2 * BUILDING_RADIUS_LEAST * 2 * BUILDING_RADIUS_LEAST;
        }

        void paintUnits()
        {
            for (const MCMissionUnitSource& unit : _mission.Units)
            {
                _canvas.unit(middle(unit.At), unitRadius(), sideColor(unit.Side), unit.Facing);
                _names.take(PictureCanvas::around(middle(unit.At), unitRadius() + 1));
            }
        }

        // The grid and the names.

        void paintGrid()
        {
            int32_t step = GRID_STEPS.back();

            for (const int32_t cells : GRID_STEPS)
            {
                if (cells * _cell >= GRID_PIXELS_LEAST)
                {
                    step = cells;
                    break;
                }
            }

            const auto firstOf = [step](int32_t cell) { return (cell + step - 1) / step * step; };

            for (int32_t col = firstOf(_area.left); col <= _area.right; col += step)
            {
                const auto px = static_cast<int32_t>(x(col));

                for (int32_t py = _frame.top; py < _frame.bottom; py++)
                {
                    _canvas.set(px, py, PICTURE_INK, GRID_SHARE);
                }

                const std::string number = std::to_string(col);
                _canvas.write(number, px - _canvas.font().width(number) / 2, _frame.top - _canvas.font().height() - 4,
                              PICTURE_TEXT);
            }

            for (int32_t row = firstOf(_area.top); row <= _area.bottom; row += step)
            {
                const auto py = static_cast<int32_t>(y(row));

                for (int32_t px = _frame.left; px < _frame.right; px++)
                {
                    _canvas.set(px, py, PICTURE_INK, GRID_SHARE);
                }

                const std::string number = std::to_string(row);
                _canvas.write(number, _frame.left - _canvas.font().width(number) - 5, py - _canvas.font().height() / 2,
                              PICTURE_TEXT);
            }
        }

        void nameUnit(const MCMissionUnitSource& unit)
        {
            if (_area.contains(unit.At.Col, unit.At.Row))
            {
                _names.add(unit.Name, PictureCanvas::around(middle(unit.At), unitRadius()));
            }
        }

        void nameObject(const EditorObject& object, const std::string& name)
        {
            if (!_area.contains(object.cellCol, object.cellRow) || name.empty())
            {
                return;
            }

            if (isOfMission(object) && isSmall(object))
            {
                _names.add(name, PictureCanvas::around(middle({.Col = object.cellCol, .Row = object.cellRow}),
                                                       BUILDING_RADIUS_LEAST));
                return;
            }

            const std::vector<MCMapCell> cells = cellsOf(object);
            const auto [left, right] = std::ranges::minmax(cells | std::views::transform(&MCMapCell::Col));
            const auto [top, bottom] = std::ranges::minmax(cells | std::views::transform(&MCMapCell::Row));
            _names.add(name, {static_cast<int32_t>(x(left)), static_cast<int32_t>(y(top)),
                              static_cast<int32_t>(x(right + 1)), static_cast<int32_t>(y(bottom + 1))});
        }

        void nameThings()
        {
            std::ranges::for_each(_mission.Units, [this](const MCMissionUnitSource& unit) { nameUnit(unit); });
            std::vector<const EditorObject*> others;

            for (const EditorObject* object : _map.objects)
            {
                if (const auto building = std::ranges::find_if(
                        _mission.Buildings, [object](const MCMissionBuilding& known) { return isAt(known, *object); });
                    building != _mission.Buildings.end())
                {
                    nameObject(*object, building->Name);
                }
                else if (!isAreaFlag(object->id) && !isSingleTree(*object))
                {
                    others.push_back(object);
                }
            }

            if (_cell < ALL_NAMES_CELL)
            {
                return;
            }

            // The largest first: a lamp's name gives way to a factory's.
            std::ranges::stable_sort(others, std::ranges::greater(),
                                     [](const EditorObject* object) { return cellsOf(*object).size(); });
            std::ranges::for_each(others,
                                  [this](const EditorObject* object) { nameObject(*object, typeName(object->id)); });
        }

        // What the colors mean.

        enum class Mark
        {
            Building,
            Unit,
            Zone,
            Objective,
            North,
        };

        struct LegendItem
        {
            Mark mark;
            MCRgb color;
            std::string text;
            int32_t left = 0;
            int32_t line = 0;
        };

        void layLegend()
        {
            std::vector<bool> sides(SIDE_COLORS.size(), false);
            std::ranges::for_each(_mission.Units, [&](const MCMissionUnitSource& unit)
                                  { sides[static_cast<size_t>(unit.Side) % sides.size()] = true; });

            for (const EditorObject* object : _map.objects)
            {
                if (isOfMission(*object))
                {
                    sides[static_cast<size_t>(object->side) % sides.size()] = true;
                }
            }

            for (const int32_t side : {MCMapSide::Team1, MCMapSide::Team2, MCMapSide::Third, MCMapSide::Neutral})
            {
                if (sides[static_cast<size_t>(side)])
                {
                    _legend.push_back({Mark::Building, sideColor(side), std::string(sideName(_map, side))});
                }
            }

            if (!_map.objects.empty())
            {
                _legend.push_back({Mark::Building, SCENERY_COLOR,
                                   _mission.Buildings.empty() ? "building" : "building with no part in the mission"});
            }

            if (!_mission.Units.empty())
            {
                _legend.push_back({Mark::Unit, sideColor(_mission.Units[0].Side), "unit, the way it faces"});
            }

            for (size_t team = 0; team < _mission.DropZones.size(); team++)
            {
                if (!_mission.DropZones[team].empty())
                {
                    const int32_t side = team == 0 ? MCMapSide::Team1 : MCMapSide::Team2;
                    _legend.push_back(
                        {Mark::Zone, sideColor(side), std::format("drop zone, {}", sideName(_map, side))});
                }
            }

            const auto isMarked = [](const MCMissionObjective& objective)
            { return objective.At.has_value() || !objective.Targets.empty(); };

            if (std::ranges::any_of(_mission.Objectives[0], isMarked) ||
                std::ranges::any_of(_mission.Objectives[1], isMarked))
            {
                _legend.push_back({Mark::Objective, OBJECTIVE_COLOR, "objective"});
            }

            if (std::ranges::contains(_offLimits, true))
            {
                _legend.push_back({Mark::Building, mixedColor(plainGroundColor(), PICTURE_PAPER, OFF_LIMITS_SHARE),
                                   "where units can't go"});
            }

            _legend.push_back({Mark::North, PICTURE_TEXT, "north in the game"});
            const int32_t right = (std::max)(_frame.right, LEGEND_WIDTH_LEAST);
            int32_t left = MARGIN;

            for (LegendItem& item : _legend)
            {
                const int32_t width = LEGEND_MARK * 4 + _canvas.font().width(item.text);

                if (left > MARGIN && left + width > right)
                {
                    left = MARGIN;
                    _legendLines++;
                }

                item.left = left;
                item.line = _legendLines - 1;
                left += width + LEGEND_GAP;
                _legendWidth = (std::max)(_legendWidth, left);
            }
        }

        void paintLegend()
        {
            // The marks are drawn as the map's own are, which stay on the map.
            const int32_t bottom = _canvas.image().Height;
            _canvas.setFrame({0, 0, _canvas.image().Width, bottom});

            for (const LegendItem& item : _legend)
            {
                const int32_t top = bottom - (_legendLines - item.line) * LEGEND_LINE;
                const MCPoint at = {static_cast<double>(item.left + LEGEND_MARK), top + LEGEND_LINE / 2.0};
                constexpr double RADIUS = LEGEND_MARK;

                switch (item.mark)
                {
                    case Mark::Building:
                        _canvas.square(at, RADIUS, item.color);
                        break;
                    case Mark::Unit:
                        _canvas.unit(at, RADIUS - 1, item.color, 0);
                        break;
                    case Mark::Zone:
                        _canvas.zone(at, RADIUS, item.color);
                        break;
                    case Mark::Objective:
                        _canvas.ring(at, RADIUS, 2.0, item.color);
                        break;
                    case Mark::North:
                    {
                        // The game looks at the map from its bottom right corner.
                        _canvas.line({at.X + RADIUS, at.Y + RADIUS}, {at.X - RADIUS, at.Y - RADIUS}, 1.6, item.color);
                        _canvas.line({at.X - RADIUS, at.Y - RADIUS}, {at.X + 1, at.Y - RADIUS}, 1.6, item.color);
                        _canvas.line({at.X - RADIUS, at.Y - RADIUS}, {at.X - RADIUS, at.Y + 1}, 1.6, item.color);
                        break;
                    }
                }

                _canvas.write(item.text, item.left + LEGEND_MARK * 4, top + (LEGEND_LINE - _canvas.font().height()) / 2,
                              PICTURE_TEXT);
            }
        }

        MapPicture finished()
        {
            const raster::MCImage& image = _canvas.image();
            MapPicture picture{.width = image.Width,
                               .height = image.Height,
                               .cellSize = _cell,
                               .left = MARGIN,
                               .top = MARGIN,
                               .namesLeftOut = std::move(_leftOut)};
            picture.rgb.reserve(image.Rgb.size());
            std::ranges::transform(image.Rgb, std::back_inserter(picture.rgb), [](double value)
                                   { return static_cast<uint8_t>((std::clamp)(value + 0.5, 0.0, 255.0)); });
            return picture;
        }

        static constexpr int32_t LEGEND_WIDTH_LEAST = 420;

        EditorMap& _map;
        const MCMissionSource& _mission;
        CellArea _area;
        const std::vector<bool>& _offLimits;
        PictureCanvas _canvas;
        int32_t _cols;
        int32_t _rows;
        int32_t _cell;
        /// <summary>The map's part of the picture.</summary>
        PictureBox _frame;
        std::vector<LegendItem> _legend;
        int32_t _legendLines = 1;
        int32_t _legendWidth = 0;
        PictureNames _names;
        std::vector<std::string> _leftOut;
    };
}

MapPicture drawMap(EditorMap& map, const MCMissionSource& mission, const CellArea& area,
                   const std::vector<bool>& offLimits, const PictureFont& font)
{
    return MapPainter(map, mission, area, offLimits, font).paint();
}
