#include "stdafx.h"
#include "MapCommandParts.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorTile.h"
#include "FileNumbers.h"
#include "MapOverlay.h"
#include "MissionFile.h"
#include "MoverObject.h"
#include "ObjectLibrary.h"
#include "PieceCatalog.h"
#include "TileLibrary.h"
#include "mission/MCEventSentence.h"
#include "mission/MCMissionEventFields.h"

#include <format>
#include <set>
#include <unordered_map>

// The map command's show: what a map has on it, whole or an area with its ground, and what can be put on it.

namespace
{
    /// <summary>The most places of a type that the text lists; the JSON lists them all.</summary>
    constexpr size_t PLACES_SHOWN = 12;
    /// <summary>The widest area whose ground the text draws, in tiles.</summary>
    constexpr int32_t GROUND_TILES_SHOWN = 60;
    /// <summary>The letters of the ground, by TerrainTexture, and what the legend calls them.</summary>
    constexpr std::string_view TEXTURE_LETTERS = "dgrmcwCk";
    /// <summary>The letters of what's laid on it, by OverlayKind and UnlistedKind.</summary>
    constexpr std::string_view OVERLAY_LETTERS = "FWRLTPDBXuHKEo";
    /// <summary>The overlays where a dirt road ends at a paved one, in the game's list of tiles.</summary>
    constexpr int32_t FIRST_ROAD_END = 3572;
    constexpr int32_t LAST_ROAD_END = 3575;
    constexpr char MIXED_WATER = '~';

    /// <summary>Lines of the report, and the same facts in its JSON.</summary>
    class Showing
    {
    public:
        Showing(CommandMap& open, const CellArea& area, bool isArea)
            : _open(open)
            , _map(open.map())
            , _area(area)
            , _isArea(isArea)
            , _hasMission(open.hasMission())
            , _isShown(_hasMission && open.mistakes() == 0)
            , _mission(open.mistakes() == 0 ? missionOf(open.map()) : MCMissionSource{})
        {
        }

        CommandReport show()
        {
            showMap();

            if (_isArea)
            {
                showGround();
            }

            if (_isShown)
            {
                showBuildings();
                showUnits();
                showZones();
            }

            // An area has no objectives or events of its own.
            if (_isShown && !_isArea)
            {
                showObjectives();
                showEvents();
            }

            showOthers();
            showLaid();
            return std::move(_report);
        }

    private:
        void line(const std::string& text) { _report.text += text + "\n"; }

        void heading(size_t count, std::string_view one, std::string_view many)
        {
            line(count == 0 ? std::format("\nNo {}.", many) : std::format("\n{}:", counted(count, one, many)));
        }

        void showMap()
        {
            const int32_t cells = _map.maxRow * MAP_CELLS_PER_TILE;
            const std::string_view set = tileSetStringOffset != 0 ? "Cermak" : "Port Arthur";
            // Only a mission says which a map is: without one it's opened as a match's, or as what was last saved.
            const MCOrderedJson kind =
                _isShown ? MCOrderedJson(_map.isMatchMap() ? "match" : "solo") : MCOrderedJson(nullptr);
            const std::string_view kindText = !_isShown           ? "a map"
                                              : _map.isMatchMap() ? "a match map"
                                                                  : "a single-player map";
            _report.json = {{"map", _open.name},       {"own", _open.own},       {"kind", kind},
                            {"title", _mission.Title}, {"tile set", set},        {"tiles", _map.maxRow + 1},
                            {"cells", cells},          {"mission", _hasMission}, {"added", _open.added}};
            line(std::format("{}: {}{}, {}, {} tiles, cells 0 to {} each way{}.", _open.name,
                             _mission.Title.empty() ? "" : std::format("\"{}\", ", _mission.Title), kindText, set,
                             _map.maxRow + 1, cells - 1,
                             _open.own     ? ""
                             : _open.added ? ", an added map"
                                           : ", one of the game's own"));

            if (_open.mistakes() > 0)
            {
                _report.json["mistakes"] = _open.mistakes();
                line(_open.whyMissionIsnt("shown"));
            }
            else if (!_hasMission)
            {
                line(_open.own ? std::format("It has no mission yet: {} would be its text.", _open.textName())
                               : std::string("It is a ground alone: it has no mission."));
            }

            if (_isArea)
            {
                _report.json["area"] = {_area.left, _area.top, _area.right, _area.bottom};
                line(std::format("Shown: cells {} to {}.", cellText(_area.left, _area.top),
                                 cellText(_area.right, _area.bottom)));
            }

            showOffLimits();
        }

        void showOffLimits()
        {
            const std::vector<bool> offLimits = offLimitsOf(_open);
            const auto cols = static_cast<size_t>(_map.maxRow * MAP_CELLS_PER_TILE);
            size_t count = 0;

            for (size_t place = 0; place < offLimits.size(); place++)
            {
                const auto col = static_cast<int32_t>(place % cols);
                const auto row = static_cast<int32_t>(place / cols);
                count += offLimits[place] && _area.contains(col, row) ? 1 : 0;
            }

            _report.json["off limits"] = count;

            if (count > 0)
            {
                const auto cells = static_cast<size_t>(_area.right - _area.left + 1) *
                                   static_cast<size_t>(_area.bottom - _area.top + 1);
                line(std::format(
                    "Units can't go to {} of {} {} cells: the map's corners, and water and cliffs that reach them.",
                    count, _isArea ? "these" : "its", cells));
            }
        }

        /// <summary>The tiles of the area: a letter each, then their corners' heights.</summary>
        void showGround()
        {
            const int32_t left = _area.left / MAP_CELLS_PER_TILE;
            const int32_t top = _area.top / MAP_CELLS_PER_TILE;
            const int32_t right = _area.right / MAP_CELLS_PER_TILE;
            const int32_t bottom = _area.bottom / MAP_CELLS_PER_TILE;
            const bool isDrawn = right - left < GROUND_TILES_SHOWN && bottom - top < GROUND_TILES_SHOWN;
            std::string grounds;
            std::string heights;
            std::set<uint8_t> textures;
            std::set<int32_t> kinds;
            bool hasShore = false;
            MCOrderedJson tiles = MCOrderedJson::array();

            for (int32_t row = top; row <= bottom; row++)
            {
                grounds += std::format("{:>6} ", row * MAP_CELLS_PER_TILE);
                heights += std::format("{:>6} ", row * MAP_CELLS_PER_TILE);

                for (int32_t col = left; col <= right; col++)
                {
                    const EditorTile& tile = *_map.getTile(col, row);
                    const uint8_t texture = groundOf(tile);
                    const int32_t kind = laidOn(tile);
                    const bool isShore =
                        texture != TEXTURE_WATER && tile.concIndex == -1 && tile.cropIndex == -1 && hasWater(tile);
                    char letter = isShore ? MIXED_WATER : TEXTURE_LETTERS[texture];
                    hasShore = hasShore || (isShore && kind == OVERLAY_NONE);

                    if (kind != OVERLAY_NONE)
                    {
                        letter = OVERLAY_LETTERS[static_cast<size_t>(kind)];
                        kinds.insert(kind);
                    }
                    else if (!isShore)
                    {
                        textures.insert(texture);
                    }

                    grounds += std::format(" {} ", letter);
                    heights += std::format("{:>2} ", tile.elevations[0]);
                    MCOrderedJson json = {{"at", cellJson(col * MAP_CELLS_PER_TILE, row * MAP_CELLS_PER_TILE)},
                                          {"ground", groundName(texture)},
                                          {"heights", tile.elevations}};

                    if (kind != OVERLAY_NONE)
                    {
                        json["laid"] = laidName(kind);
                    }

                    tiles.push_back(std::move(json));
                }

                grounds += "\n";
                heights += "\n";
            }

            _report.json["ground"] = std::move(tiles);

            if (!isDrawn)
            {
                line(std::format("The ground is drawn for up to {} cells a side.",
                                 GROUND_TILES_SHOWN * MAP_CELLS_PER_TILE));
                return;
            }

            std::string columns = std::string(7, ' ');

            for (int32_t col = left; col <= right; col++)
            {
                // Every other tile: a column's number may be as wide as a tile's letter.
                columns += (col - left) % 2 == 0 ? std::format("{:<6}", col * MAP_CELLS_PER_TILE) : "";
            }

            std::string legend;
            const auto explain = [&legend](char letter, const std::string& name)
            { legend += std::format("{}{} {}", legend.empty() ? "" : ", ", letter, name); };
            std::ranges::for_each(textures,
                                  [&](uint8_t texture) { explain(TEXTURE_LETTERS[texture], groundName(texture)); });
            std::ranges::for_each(kinds, [&](int32_t kind)
                                  { explain(OVERLAY_LETTERS[static_cast<size_t>(kind)], laidName(kind)); });

            if (hasShore)
            {
                explain(MIXED_WATER, "shore");
            }

            line(std::format("\nThe ground, a letter a tile (3 cells), each named by its first cell: {}.", legend));
            line(columns);
            _report.text += grounds;
            line("\nHeights, at each tile's top left corner:");
            line(columns);
            _report.text += heights;
        }

        /// <summary>The number that the game's scripts call something by.</summary>
        static void addNumber(MCOrderedJson& json, std::string& lines, int32_t part)
        {
            // Of a unit that joins the player, what the mission's script has it by.
            const std::string number = MCPartInScript(part);

            if (MCIsJoiningUnit(part))
            {
                json["number"] = number;
            }
            else
            {
                json["number"] = part;
            }

            lines += std::format(", number {}", number);
        }

        /// <summary>
        /// The number the game gives <paramref name="object"/>, a building, by its place in the map's file: a file the 1998
        /// editor wrote may have a tile's in another order than the editor counts them.
        /// </summary>
        int32_t numberOf(const EditorObject& object) const
        {
            const std::unordered_map<int32_t, FileNumbers::Cell>& inFile = _map.numbersInFile.inPlay();
            const auto found = std::ranges::find(inFile, FileNumbers::Cell(object.cellCol, object.cellRow),
                                                 [](const auto& numbered) { return numbered.second; });
            return found != inFile.end() ? found->first : _map.objectPartId(object);
        }

        void showBuildings()
        {
            _report.json["buildings"] = MCOrderedJson::array();
            std::string lines;
            size_t count = 0;

            for (const MCMissionBuilding& building : _mission.Buildings)
            {
                _ofMission.insert({building.At.Col, building.At.Row});

                if (!_area.contains(building.At.Col, building.At.Row))
                {
                    continue;
                }

                MCOrderedJson json = {{"name", building.Name},
                                      {"type", building.Type},
                                      {"at", cellJson(building.At.Col, building.At.Row)}};
                lines += std::format("  \"{}\", {} {}", building.Name, building.Type,
                                     cellText(building.At.Col, building.At.Row));
                const EditorObject* object = _map.objectStandingAt(building.At.Col, building.At.Row);
                const int32_t side = object != nullptr ? object->side : building.Side.value_or(MCMapSide::Neutral);

                if (side != MCMapSide::Neutral)
                {
                    json["side"] = sideName(_map, side);
                    lines += std::format(", {}", sideName(_map, side));
                }

                if (!building.Controls.empty())
                {
                    json["controls"] = building.Controls;
                    std::string names;

                    for (const std::string& name : building.Controls)
                    {
                        names += std::format("{}\"{}\"", names.empty() ? "" : ", ", name);
                    }

                    lines += std::format(", controls {}", names);
                }

                if (!building.Label.empty())
                {
                    json["label"] = building.Label;
                    lines += std::format(", label \"{}\"", building.Label);
                }

                if (building.Animation != 0)
                {
                    json["animation"] = building.Animation;
                    lines += std::format(", animation {}", building.Animation);
                }

                if (object != nullptr)
                {
                    addNumber(json, lines, numberOf(*object));
                }

                lines += "\n";
                count++;
                _report.json["buildings"].push_back(std::move(json));
            }

            heading(count, "building with a part in the mission", "buildings with a part in the mission");
            _report.text += lines;
        }

        void showUnits()
        {
            _report.json["units"] = MCOrderedJson::array();
            std::string lines;
            size_t count = 0;

            for (const MCMissionUnitSource& unit : _mission.Units)
            {
                if (!_area.contains(unit.At.Col, unit.At.Row))
                {
                    continue;
                }

                const std::string_view orders = MCMissionWords::Orders[static_cast<size_t>(unit.Orders.Do)];
                MCOrderedJson json = {{"name", unit.Name},
                                      {"type", unit.Type},
                                      {"at", cellJson(unit.At.Col, unit.At.Row)},
                                      {"side", sideName(_map, unit.Side)},
                                      {"orders", orders}};
                lines += std::format("  \"{}\", {} {}, {}, {}", unit.Name, unit.Type,
                                     cellText(unit.At.Col, unit.At.Row), sideName(_map, unit.Side), orders);

                if (!unit.Orders.Target.empty())
                {
                    json["target"] = unit.Orders.Target;
                    lines += std::format(" \"{}\"", unit.Orders.Target);
                }

                if (unit.Orders.Wall.has_value())
                {
                    json["wall"] = cellJson(unit.Orders.Wall->Col, unit.Orders.Wall->Row);
                    lines += std::format(" wall {}", cellText(unit.Orders.Wall->Col, unit.Orders.Wall->Row));
                }

                for (const MCMapCell& point : unit.Orders.Path)
                {
                    json["path"].push_back(cellJson(point.Col, point.Row));
                    lines += " " + cellText(point.Col, point.Row);
                }

                for (const MCMissionOrders& next : unit.Then)
                {
                    const std::string_view word = MCMissionWords::Orders[static_cast<size_t>(next.Do)];
                    json["then"].push_back(word);
                    lines += std::format(", then {}", word);
                }

                if (unit.Entry != MCUnitEntry::InPlay)
                {
                    const std::string entry = MCMissionWords::EntryText(unit.Entry);
                    json["comes in at"] = entry;
                    lines += std::format(", comes in at \"{}\"", entry);
                }

                if (unit.RepairsAt > 0)
                {
                    json["repairs at"] = unit.RepairsAt;
                    lines += std::format(", repairs at {} %", unit.RepairsAt);
                }

                if (unit.FocusFire)
                {
                    json["focus fire"] = true;
                    lines += ", focuses fire";
                }

                if (!unit.Script.empty())
                {
                    json["script"] = unit.Script;
                    lines += std::format(", script \"{}\"", unit.Script);
                }

                for (const auto& [key, file] :
                     {std::pair("unit file", unit.UnitFile), std::pair("pilot file", unit.PilotFile)})
                {
                    if (!file.empty())
                    {
                        json[key] = file;
                        lines += std::format(", {} {}", key, file);
                    }
                }

                if (unit.Body != 0)
                {
                    json["body"] = unit.Body;
                    lines += std::format(", body {}", unit.Body);
                }

                if (const auto* const mover = static_cast<const MoverObject*>(_map.moverAt(unit.At.Col, unit.At.Row));
                    mover != nullptr)
                {
                    addNumber(json, lines, _map.unitPartId(*mover, mover->side));
                }

                lines += "\n";
                count++;
                _report.json["units"].push_back(std::move(json));
            }

            heading(count, "unit", "units");
            _report.text += lines;
        }

        /// <summary>The mission's events in words.</summary>
        void showEvents()
        {
            _report.json["events"] = MCOrderedJson::array();
            std::string lines;

            for (const MCMissionEvent& event : _mission.Events)
            {
                MCOrderedJson json = {{"name", event.Name}};
                lines += std::format("  \"{}\"{}:\n", event.Name, event.Again ? ", again and again" : "");
                const auto list = [&]<typename Part>(std::string_view key, const std::vector<Part>& parts)
                {
                    for (const Part& part : parts)
                    {
                        const std::string sentence = MCEventSentence(part, _mission);
                        json[std::string(key)].push_back(sentence);
                        lines += std::format("    {}: {}\n", key, sentence);
                    }
                };

                list(MCMissionFields::WhenKey, event.When);
                list(MCMissionFields::OnlyIfKey, event.OnlyIf);
                list(MCMissionFields::DoKey, event.Do);
                _report.json["events"].push_back(std::move(json));
            }

            heading(_mission.Events.size(), "event", "events");
            _report.text += lines;
        }

        void showZones()
        {
            _report.json["drop zones"] = MCOrderedJson::object();
            std::string lines;
            size_t count = 0;

            for (size_t team = 0; team < _mission.DropZones.size(); team++)
            {
                std::string cells;

                for (const auto& [at, formation] : _mission.DropZones[team])
                {
                    if (_area.contains(at.Col, at.Row))
                    {
                        const std::string_view facing = MCMissionWords::Ways[static_cast<size_t>(formation.Facing)];
                        const std::string_view square = MCMissionWords::Ways[static_cast<size_t>(formation.Square)];
                        const bool isStart = formation == MCDropZoneFormation{};
                        const MCOrderedJson place = cellJson(at.Col, at.Row);
                        _report.json["drop zones"][teamName(_map, team)].push_back(
                            isStart ? place
                                    : MCOrderedJson::object({{"at", place}, {"facing", facing}, {"square", square}}));
                        cells += " " + cellText(at.Col, at.Row);
                        cells += isStart ? "" : std::format(" (faces {}, square {})", facing, square);

                        if (formation.Units < MCDropZone::Units)
                        {
                            _report.json["drop zones"][teamName(_map, team)].back()["units"] = formation.Units;
                            cells +=
                                std::format(" (up to {} {})", formation.Units, formation.Units == 1 ? "unit" : "units");
                        }

                        if (formation.First != MCDropZone::Offset{})
                        {
                            MCOrderedJson& zone = _report.json["drop zones"][teamName(_map, team)].back();
                            zone["shift x"] = formation.First.X;
                            zone["shift y"] = formation.First.Y;
                            cells +=
                                std::format(" (the first {}, {} from there)", formation.First.X, formation.First.Y);
                        }

                        if (formation.Rest.has_value())
                        {
                            MCOrderedJson& others = _report.json["drop zones"][teamName(_map, team)].back()["others"];
                            std::string places;

                            for (const MCDropZone::Offset& from : *formation.Rest)
                            {
                                others.push_back({from.X, from.Y});
                                places += std::format("{}[{}, {}]", places.empty() ? "" : ", ", from.X, from.Y);
                            }

                            cells += std::format(" (the others {} from the first)", places);
                        }

                        count++;
                    }
                }

                lines += cells.empty() ? "" : std::format("  {}:{}\n", teamName(_map, team), cells);
            }

            heading(count, "drop zone", "drop zones");
            _report.text += lines;
        }

        void showObjectives()
        {
            _report.json["objectives"] = MCOrderedJson::object();
            std::string lines;
            size_t count = 0;

            for (size_t team = 0; team < _mission.Objectives.size(); team++)
            {
                for (const MCMissionObjective& objective : _mission.Objectives[team])
                {
                    const std::string_view what = MCMissionWords::Objectives[static_cast<size_t>(objective.Do)];
                    MCOrderedJson json = {{"do", what}, {"description", objective.Description}};
                    lines += std::format("  {}: {}", teamName(_map, team), what);

                    if (!objective.Targets.empty())
                    {
                        json["targets"] = objective.Targets;

                        for (const std::string& target : objective.Targets)
                        {
                            lines += std::format(" \"{}\"", target);
                        }
                    }

                    if (objective.At.has_value())
                    {
                        json["at"] = cellJson(objective.At->Col, objective.At->Row);
                        json["radius"] = objective.Radius;
                        lines += std::format(" {} within {} metres", cellText(objective.At->Col, objective.At->Row),
                                             objective.Radius);
                    }

                    lines += objective.Primary ? "\n" : ", secondary\n";
                    count++;
                    _report.json["objectives"][teamName(_map, team)].push_back(std::move(json));
                }
            }

            heading(count, "objective", "objectives");
            _report.text += lines;
        }

        /// <summary>What stands on the map without a part in the mission, a line a type.</summary>
        void showOthers()
        {
            std::map<std::string, std::vector<MCMapCell>> places;
            size_t count = 0;

            for (const EditorObject* object : _map.objects)
            {
                const std::pair cell(object->cellCol, object->cellRow);

                if (_area.contains(cell.first, cell.second) && (isAreaFlag(object->id) || !_ofMission.contains(cell)))
                {
                    places[typeName(object->id)].push_back({.Col = cell.first, .Row = cell.second});
                    count++;

                    if (isSingleTree(*object))
                    {
                        _trees.insert(typeName(object->id));
                    }
                }
            }

            // "Other" than the mission's buildings, where the lines before it are about them.
            const std::string other = _hasMission ? "other " : "";
            heading(count, other + "thing on the map", other + "things on the map");
            _report.json["others"] = MCOrderedJson::object();

            size_t trees = 0;

            for (const auto& [type, cells] : places)
            {
                MCOrderedJson& json = _report.json["others"][type];
                std::ranges::for_each(cells,
                                      [&json](const MCMapCell& at) { json.push_back(cellJson(at.Col, at.Row)); });

                // There are hundreds on a map: the text has their number.
                if (_trees.contains(type) && !_isArea)
                {
                    trees += cells.size();
                    continue;
                }

                std::string shown;

                for (size_t i = 0; i < (std::min)(cells.size(), PLACES_SHOWN); i++)
                {
                    shown += " " + cellText(cells[i].Col, cells[i].Row);
                }

                if (cells.size() > PLACES_SHOWN)
                {
                    shown += std::format(" and {} more", cells.size() - PLACES_SHOWN);
                }

                line(std::format("  {} {}:{}", cells.size(), type, shown));
            }

            if (trees > 0)
            {
                line(std::format("  {} on their own", counted(trees, "tree", "trees")));
            }
        }

        /// <summary>The roads, walls, bridges and forest, by how many tiles have each.</summary>
        void showLaid()
        {
            std::map<int32_t, size_t> tiles;

            for (int32_t row = _area.top / MAP_CELLS_PER_TILE; row <= _area.bottom / MAP_CELLS_PER_TILE; row++)
            {
                for (int32_t col = _area.left / MAP_CELLS_PER_TILE; col <= _area.right / MAP_CELLS_PER_TILE; col++)
                {
                    if (const int32_t kind = laidOn(*_map.getTile(col, row)); kind != OVERLAY_NONE)
                    {
                        tiles[kind]++;
                    }
                }
            }

            _report.json["laid"] = MCOrderedJson::object();
            std::string laid;

            for (const auto& [kind, count] : tiles)
            {
                _report.json["laid"][laidName(kind)] = count;
                laid += std::format("{}{} {}", laid.empty() ? "" : ", ", laidName(kind), count);
            }

            line(laid.empty() ? "\nNo roads, walls, bridges or forest."
                              : std::format("\nLaid on the ground, in tiles: {}.", laid));
        }

        CommandMap& _open;
        EditorMap& _map;
        CellArea _area;
        bool _isArea;
        bool _hasMission;
        /// <summary>Whether that is the mission its text says: with mistakes in it, the map has the one last saved.</summary>
        bool _isShown;
        MCMissionSource _mission;
        /// <summary>The cells of the mission's buildings.</summary>
        std::set<std::pair<int32_t, int32_t>> _ofMission;
        /// <summary>The types that are trees.</summary>
        std::set<std::string> _trees;
        CommandReport _report;
    };

    /// <summary>What can be painted, laid and placed on the open map, by the palette's pages.</summary>
    CommandReport showTypes(const std::string& name, bool isMatch)
    {
        CommandReport report;
        report.json["map"] = name;
        const auto addPage = [&report](std::string_view word, const std::string& heading, PiecePage page, int32_t kind)
        {
            std::string line;
            MCOrderedJson names = MCOrderedJson::array();

            for (const Piece& piece : piecesOf(page, kind))
            {
                const std::string piecesName = trimmedName(piece.name);
                line += (line.empty() ? "" : ", ") + piecesName;
                names.push_back(piecesName);
            }

            report.text += std::format("  {}{}{}\n", heading, heading.empty() ? "" : ": ", line);
            (heading.empty() ? report.json[word] : report.json[word][heading]) = std::move(names);
        };

        report.text = "To paint:\n";
        addPage("paint", "", PiecePage::Terrains, 0);
        report.text += "\nTo lay:\n";
        addPage("lay", "", PiecePage::Overlays, 0);

        for (const PiecePage page : {PiecePage::Buildings, PiecePage::Units})
        {
            const bool isBuildings = page == PiecePage::Buildings;
            report.text += isBuildings ? "\nTo place:\n" : "\nUnits, for the mission's text:\n";

            for (const PieceKind& kind : kindsOf(page, isMatch))
            {
                addPage(isBuildings ? "place" : "units", utf8(kind.name), page, kind.value);
            }
        }

        return report;
    }
}

CommandReport showCommand(const CommandOptions& options)
{
    const CommandResult<std::unique_ptr<CommandMap>> open = openCommandMap(options.name);

    if (!open)
    {
        return CommandReport::notRun(open.error());
    }

    if (options.types)
    {
        return showTypes((*open)->name, (*open)->map().isMatchMap());
    }

    const CommandResult<CellArea> area = areaOf((*open)->map(), options);

    if (!area)
    {
        return CommandReport::notRun(area.error());
    }

    return Showing(**open, *area, options.at.has_value()).show();
}

std::string groundName(uint8_t texture)
{
    for (const Piece& piece : piecesOf(PiecePage::Terrains, 0))
    {
        if (piece.art.kind == texture)
        {
            std::string name = utf8(piece.name);

            // Concrete and crops have several looks, each with its number.
            if (piece.data > 0)
            {
                name.resize(name.rfind(' '));
            }

            return name;
        }
    }

    return "Ground";
}

std::string laidName(int32_t kind)
{
    switch (kind)
    {
        case LAID_ROAD_END:
            return "Dirt Road End";
        case LAID_OTHER:
            return "Other Overlay";
        default:
            return utf8(tileLibrary->overlayName(kind));
    }
}

int32_t laidOn(const EditorTile& tile)
{
    if (tile.overlay == nullptr)
    {
        return OVERLAY_NONE;
    }

    const auto* const kind =
        std::ranges::find_if(tile.overlay->kinds, [](int32_t corner) { return corner != OVERLAY_NONE; });

    if (kind != std::end(tile.overlay->kinds))
    {
        return *kind;
    }

    const int32_t tileId = tile.overlay->tileId;
    return tileId >= FIRST_ROAD_END && tileId <= LAST_ROAD_END ? LAID_ROAD_END : LAID_OTHER;
}

bool hasWaterAt(const EditorTile& tile, int32_t corner)
{
    return tile.elevations[corner] == 0 || tile.textures[corner] == TEXTURE_WATER;
}

uint8_t groundOf(const EditorTile& tile)
{
    constexpr int32_t CORNERS = 4;

    if (tile.concIndex != -1 || tile.cropIndex != -1)
    {
        return tile.concIndex != -1 ? TEXTURE_CONC : TEXTURE_CROP;
    }

    std::array<int32_t, TEXTURE_SLOTS> corners = {};

    for (int32_t corner = 0; corner < CORNERS; corner++)
    {
        const uint8_t texture = hasWaterAt(tile, corner) ? TEXTURE_WATER : tile.textures[corner];

        if (texture < TEXTURE_SLOTS)
        {
            corners[texture]++;
        }
    }

    return static_cast<uint8_t>(std::ranges::max_element(corners) - corners.begin());
}

bool hasWater(const EditorTile& tile)
{
    return hasWaterAt(tile, 0) || hasWaterAt(tile, 1) || hasWaterAt(tile, 2) || hasWaterAt(tile, 3);
}
