#include "stdafx.h"
#include "MissionReader.h"

#include <algorithm>

#include "BuildingLooks.h"
#include "ControlLink.h"
#include "MissionFile.h"
#include "ObjectLibrary.h"
#include "StaticObject.h"
#include "platform/MCWindows1252.h"

namespace
{
    /// <summary>A side as a script says it: its name in the game's includes, or its number.</summary>
    struct SideWord
    {
        std::string_view word;
        int32_t side;
    };

    // The numbers are a save's, for a building that has no row of its own (sidesOfTaken).
    constexpr std::array<SideWord, 8> SIDE_WORDS = {{{"neutral", MCMapSide::Neutral},
                                                     {"0", MCMapSide::Neutral},
                                                     {"clan", MCMapSide::Team2},
                                                     {"-1", MCMapSide::Team2},
                                                     {"inner_sphere", MCMapSide::Team1},
                                                     {"1", MCMapSide::Team1},
                                                     {"renegades", MCMapSide::Third},
                                                     {"3", MCMapSide::Third}}};

    std::optional<int32_t> sideOf(std::string_view word)
    {
        const auto found = std::ranges::find(SIDE_WORDS, word, &SideWord::word);
        return found != SIDE_WORDS.end() ? std::optional(found->side) : std::nullopt;
    }
}

EditorObject* MissionReader::meantBy(int32_t partId) const
{
    if (_isByCell)
    {
        return structureByCell(partId);
    }

    EditorObject* const object = _map.structureInFile(partId);
    return object != nullptr ? object : _map.structureOfOldNumber(partId);
}

EditorObject* MissionReader::structureByCell(int32_t partId) const
{
    const int32_t index = partId - MCFirstStructurePartId;

    if (index < 0)
    {
        return nullptr;
    }

    const int32_t tile = index / MCStructurePartIdsPerTile;
    return _map.structureAt(tile / MCMapBlockTiles, tile % MCMapBlockTiles, index % MCStructurePartIdsPerTile);
}

void MissionReader::findNumbersByCell()
{
    for (const ScriptLine& line : linesOfInit())
    {
        const size_t equals = line.text.find('=');
        const std::string name = line.said.substr(0, line.said.find_first_of(" ="));

        if (equals == std::string::npos || !isMadeName(name))
        {
            continue;
        }

        const int32_t number = partIdOf(std::string_view(line.text).substr(equals + 1)).value_or(0);
        const EditorObject* const inPlay = _map.structureInFile(number);
        const EditorObject* const byCell = structureByCell(number);

        if (inPlay == nullptr || byCell == nullptr || isOfKind(name, *inPlay) || !isOfKind(name, *byCell))
        {
            continue;
        }

        _isByCell = true;
        note("The game uses the number of {} for the {} at {}. The editor reads it as the {} at {}.", inQuotes(name),
             objectTypeName(inPlay->id), placeName(*inPlay), objectTypeName(byCell->id), placeName(*byCell));
    }
}

EditorObject* MissionReader::objectOf(int32_t partId)
{
    EditorObject* const object = meantBy(partId);

    if (object != nullptr && !_isByCell && _map.structureInFile(partId) == nullptr)
    {
        note("The script uses building number {}, which the game does not have, thus nothing occurs. The editor reads "
             "it "
             "as the {} at {}. In your copy, the script has its effect on that building.",
             partId, objectTypeName(object->id), placeName(*object));
    }

    return object;
}

std::optional<int32_t> MissionReader::partIdOf(std::string_view said) const
{
    if (const std::optional<int32_t> id = wholeNumberOf(said); id.has_value())
    {
        return *id >= MCFirstStructurePartId ? id : std::nullopt;
    }

    for (const std::string_view form : {"getterrainobjectpartid(?,?)", "getterrainobjectpartid(?,?,?)"})
    {
        if (const auto parts = partsOf(said, form); parts.has_value())
        {
            std::array<int32_t, 3> place = {};

            for (size_t i = 0; i < parts->size(); i++)
            {
                place[i] = wholeNumberOf((*parts)[i]).value_or(-1);
            }

            const auto [block, vertex, number] = place;
            const int32_t blocks = (_map.maxRow + 1) / MAP_BLOCK_TILES;
            const bool isPlace = block >= 0 && block < blocks * blocks && vertex >= 0 && vertex < MCMapBlockTiles &&
                                 number >= 0 && number < MCStructurePartIdsPerTile;
            return isPlace ? MCStructurePartId(block, vertex, number) : 0;
        }
    }

    return std::nullopt;
}

std::optional<EditorObject*> MissionReader::buildingOf(std::string_view said)
{
    const std::optional<int32_t> id = partIdOf(said);
    return id.has_value() ? std::optional(objectOf(*id)) : std::nullopt;
}

std::span<const ScriptLine> MissionReader::linesOfInit() const
{
    const auto first = std::ranges::find(_script.lines, "function init", &ScriptLine::text);
    return std::span(first, std::ranges::find(first, _script.lines.end(), "endfunction", &ScriptLine::text));
}

void MissionReader::readBuildings()
{
    // The control named last, whose buildings the lines after it are about.
    std::string control;
    size_t checks = 0;

    for (const ScriptLine& line : linesOfInit())
    {
        if (line.text.starts_with("if("))
        {
            checks++;
        }
        else if (line.text == "endif" && checks > 0)
        {
            checks--;
        }

        // A marker that a check moves may not be there.
        else if (!readName(line, control) && !readSide(line, control) && !readLook(line) && !readSalvage(line) &&
                 checks == 0)
        {
            readMarker(line);
        }
    }
}

bool MissionReader::readName(const ScriptLine& line, std::string& control)
{
    const size_t equals = line.text.find('=');

    if (equals == std::string::npos || !partsOf(line.text.substr(0, equals), "@").has_value())
    {
        return false;
    }

    const std::optional<EditorObject*> object = buildingOf(std::string_view(line.text).substr(equals + 1));

    if (!object.has_value())
    {
        return false;
    }

    const std::string name = line.text.substr(0, equals);

    if (name == SCRIPT_TARGET)
    {
        return true;
    }

    control = name;

    if (*object == nullptr)
    {
        noteNotThere(line, "names");
        _gone.insert(name);
        return true;
    }

    const size_t building = buildingAt(**object);
    _names[name] = building;

    // The first of two names is its own.
    if (_buildings[building].name.empty())
    {
        _buildings[building].name = line.said.substr(0, line.said.find_first_of(" ="));
    }

    return true;
}

size_t MissionReader::buildingAt(EditorObject& object)
{
    const auto [place, isNew] = _places.try_emplace(&object, _buildings.size());

    if (isNew)
    {
        _buildings.push_back({.name = {}, .object = &object});
    }

    return place->second;
}

bool MissionReader::isOnItsOwn(const EditorObject& object) const
{
    const auto place = _places.find(&object);
    return place != _places.end() &&
           (!_buildings[place->second].name.empty() || _buildings[place->second].side.has_value());
}

FoundBuilding* MissionReader::named(const std::string& name)
{
    const auto found = _names.find(name);
    return found != _names.end() ? &_buildings[found->second] : nullptr;
}

bool MissionReader::readSide(const ScriptLine& line, const std::string& control)
{
    constexpr std::string_view Changes = "objectchangesides(";
    constexpr std::string_view Alignment = "alignment=";
    const std::string_view text = line.text;
    const size_t comma = text.rfind(',');
    const size_t alignment = text.find(Alignment);

    if (alignment != std::string_view::npos && isName(line.text.substr(0, alignment)))
    {
        const std::optional<int32_t> side = sideOf(text.substr(alignment + Alignment.size()));

        if (FoundBuilding* building = named(line.text.substr(0, alignment)); building != nullptr)
        {
            building->alignment = side;
        }

        return side.has_value();
    }

    if (!text.starts_with(Changes) || !text.ends_with(')') || comma == std::string_view::npos)
    {
        return false;
    }

    const std::string what(text.substr(Changes.size(), comma - Changes.size()));
    const std::optional<int32_t> side = sideOf(text.substr(comma + 1, text.size() - comma - 2));

    if (!side.has_value())
    {
        return false;
    }

    if (isName(what))
    {
        if (FoundBuilding* building = named(what); building != nullptr)
        {
            building->side = side;
        }

        return true;
    }

    const std::optional<EditorObject*> object = buildingOf(what);

    if (!object.has_value())
    {
        return false;
    }

    if (*object == nullptr)
    {
        noteNotThere(line, "uses");
        return true;
    }

    linkOrGive(line, control, **object, *side);
    return true;
}

void MissionReader::linkOrGive(const ScriptLine& line, const std::string& control, EditorObject& object, int32_t side)
{
    FoundBuilding* const owner = named(control);

    if (isOnItsOwn(object) || owner == nullptr || !ControlLink::givesSide(objectIdClass(owner->object->id)) ||
        !ControlLink::controls(objectIdClass(owner->object->id), objectIdClass(object.id)))
    {
        _buildings[buildingAt(object)].side = side;
        return;
    }

    if (!std::ranges::contains(owner->controlled, &object))
    {
        owner->controlled.push_back(&object);
    }

    if (owner->side.value_or(MCMapSide::Neutral) != side)
    {
        note("{}: {} puts what {} controls on another side than it is on.", _script.placeOf(line), inQuotes(line.said),
             inQuotes(owner->name));
    }
}

bool MissionReader::readLook(const ScriptLine& line)
{
    constexpr std::string_view Names = "setbuildingname(";
    constexpr std::string_view Moves = "setanimation(";
    // Its type's state in play.
    constexpr std::string_view State = ",0";
    const std::string_view text = line.text;
    const size_t comma = text.rfind(',');
    const bool isLabel = text.starts_with(Names);

    if ((!isLabel && !text.starts_with(Moves)) || !text.ends_with(')') || comma == std::string_view::npos)
    {
        return false;
    }

    const std::string_view value = text.substr(comma + 1, text.size() - comma - 2);
    std::string_view what = text.substr(0, comma);
    what.remove_prefix(isLabel ? Names.size() : Moves.size());

    if (!isLabel && !what.ends_with(State))
    {
        return false;
    }

    if (!isLabel)
    {
        what.remove_suffix(State.size());
    }

    EditorObject* const object = buildingSaid(std::string(what));

    if (object == nullptr)
    {
        return false;
    }

    FoundBuilding& building = _buildings[buildingAt(*object)];

    if (const std::optional<std::string> label = isLabel ? buildingLabelOf(value) : std::nullopt;
        label.has_value() && objectLibrary->hasLabel(object->id))
    {
        building.label = *label;
        return true;
    }

    const std::optional<int32_t> animation = isLabel ? std::nullopt : wholeNumberOf(value);

    if (!animation.has_value() || *animation < 0 || *animation >= objectLibrary->animationsOf(object->id))
    {
        return false;
    }

    building.animation = *animation + 1;
    return true;
}

EditorObject* MissionReader::buildingSaid(const std::string& said)
{
    if (const FoundBuilding* const known = named(said); known != nullptr)
    {
        return known->object;
    }

    return isName(said) ? nullptr : buildingOf(said).value_or(nullptr);
}

bool MissionReader::readSalvage(const ScriptLine& line)
{
    constexpr std::string_view Gives = "setsalvage(";
    const std::string_view text = line.text;
    const size_t last = text.rfind(',');
    const size_t part = last != std::string_view::npos ? text.rfind(',', last - 1) : std::string_view::npos;

    if (_map.isMatchMap() || !text.starts_with(Gives) || !text.ends_with(')') || part == std::string_view::npos)
    {
        return false;
    }

    // One that the script rolls dice for has no number here.
    const std::optional<int32_t> number = wholeNumberOf(text.substr(part + 1, last - part - 1));
    const std::optional<int32_t> count = wholeNumberOf(text.substr(last + 1, text.size() - last - 2));
    const std::optional<std::string> name = number.has_value() ? partNameOf(*number) : std::nullopt;
    EditorObject* const object = buildingSaid(std::string(text.substr(Gives.size(), part - Gives.size())));

    if (object == nullptr || !name.has_value() || !count.has_value() || *count < 1 ||
        *count > MCMissionLimit::Salvage || !objectLibrary->isCapturable(object->id))
    {
        return false;
    }

    std::vector<MCNamedCount>& salvage = _buildings[buildingAt(*object)].salvage;

    // The game gives both of two lines of one part; a mission's text has each part once.
    if (std::ranges::contains(salvage, *name, &MCNamedCount::Name))
    {
        return false;
    }

    salvage.push_back({.Name = *name, .Count = *count});
    return true;
}

std::optional<std::string> MissionReader::partNameOf(int32_t number)
{
    const MCRefitRules::MCComponents parts = stock().parts();
    const auto part = std::ranges::find(parts, number, &MCMasterComponent::MasterID);

    if (number < 0 || part == parts.end())
    {
        return std::nullopt;
    }

    const std::string name = MCPartName(*part);
    const std::expected<uint8_t, std::string> named = MCPartNamed(parts, name);
    return named.has_value() && *named == number ? std::optional(name) : std::nullopt;
}

void MissionReader::readLabels()
{
    const MCBuildingLabelsRead read = MCBuildingLabels::In(_fitText);

    for (const MCBuildingLabel& label : read.Labels)
    {
        EditorObject* const object = _map.structureInFile(label.PartId);
        const std::string name = MCWindows1252::Utf8Of(label.Text);

        if (object != nullptr && objectLibrary->hasLabel(object->id))
        {
            _buildings[buildingAt(*object)].label = name;
        }
        else
        {
            note("The mission gives building number {} the name {}, but the editor cannot show a name there. "
                 "Your "
                 "copy will not have it.",
                 label.PartId, inQuotes(name));
        }
    }

    if (!read.IsWhole)
    {
        note("The buildings' names in the mission's file are damaged. Your copy has {}.",
             read.Labels.empty() ? std::string("none of them") : std::format("only the first {}", read.Labels.size()));
    }
}

void MissionReader::readMarker(const ScriptLine& line)
{
    if (line.text.starts_with("obj_") && line.text.ends_with(FLAG_SET))
    {
        _doneAtStart.insert(line.text.substr(0, line.text.size() - FLAG_SET.size()));
        return;
    }

    const auto parts = partsOf(line.text, "setobjectivepos(?,?,?,0.0)");

    if (!parts.has_value())
    {
        return;
    }

    const std::optional<int32_t> objective = wholeNumberOf((*parts)[0]);
    const std::optional<int32_t> x = wholeNumberOf((*parts)[1]);
    const std::optional<int32_t> y = wholeNumberOf((*parts)[2]);
    const std::optional<MCMapCell> cell = x.has_value() && y.has_value() ? groundAt(*x, *y) : std::nullopt;

    if (!objective.has_value() || !cell.has_value())
    {
        note("At {}, the script puts a marker off the map: {}.", _script.placeOf(line), inQuotes(line.said));
        return;
    }

    _markers[*objective] = *cell;
}

void MissionReader::readStations(const std::vector<ScriptCheck>& checks)
{
    for (const ScriptCheck& check : checks)
    {
        const auto name = partsOf(_script.lines[check.line].text, "if(isdead(@))then");
        FoundBuilding* const station = name.has_value() ? named(name->front()) : nullptr;

        if (station != nullptr && objectLibrary->linkClass(station->object->id) == OBJECT_CLASS_POWER_STATION)
        {
            readStation(*station, check);
        }

        readStations(check.then);
        readStations(check.otherwise);
    }
}

void MissionReader::readStation(FoundBuilding& station, const ScriptCheck& check)
{
    std::vector<EditorObject*> turnedOff;
    size_t others = 0;

    for (const ScriptCheck& off : check.then)
    {
        const auto id = partsOf(_script.lines[off.line].text, "setobjectactive(?,false)");
        EditorObject* const object = id.has_value() ? buildingOf(id->front()).value_or(nullptr) : nullptr;

        if (object == nullptr || std::ranges::contains(turnedOff, object))
        {
            continue;
        }

        if (ControlLink::controls(OBJECT_CLASS_POWER_STATION, objectIdClass(object->id)))
        {
            turnedOff.push_back(object);
        }
        else
        {
            others++;
        }
    }

    // Linked to a control, it turns off what that has too.
    std::set<const EditorObject*> ofItsControls;

    for (const FoundBuilding& control : _buildings)
    {
        if (std::ranges::contains(turnedOff, control.object))
        {
            ofItsControls.insert(control.controlled.begin(), control.controlled.end());
        }
    }

    for (EditorObject* const object : turnedOff)
    {
        if (!ofItsControls.contains(object) && !std::ranges::contains(station.controlled, object))
        {
            station.controlled.push_back(object);
        }
    }

    const auto more = std::ranges::count_if(ofItsControls, [&turnedOff](const EditorObject* building)
                                            { return !std::ranges::contains(turnedOff, building); });

    if (more > 0)
    {
        note("The power station at {} turns off a control, but not all that the control has. Your copy turns "
             "off {} "
             "more.",
             placeName(*station.object), counted(static_cast<size_t>(more), "building", "buildings"));
    }

    if (others > 0)
    {
        note("The power station at {} turns off {} that a power station can't be linked to. "
             "Your copy will not do that.",
             placeName(*station.object), counted(others, "building", "buildings"));
    }
}

bool MissionReader::isMadeName(std::string_view name)
{
    constexpr size_t Digits = 9;
    const size_t last = name.rfind('_');
    return last != std::string_view::npos && name.size() == last + 1 + Digits &&
           std::ranges::all_of(name.substr(last + 1), [](char letter) { return letter >= '0' && letter <= '9'; });
}

bool MissionReader::isOfKind(const std::string& name, const EditorObject& object)
{
    // A turret no control has: its class has no name. And any building a team is to capture has a bay's.
    constexpr std::string_view Unlinked = "unlinkedturret";
    constexpr std::string_view Captured = "mech_bay";
    std::string own = lowerOf(static_cast<const char*>(ObjectLibrary::className(objectLibrary->linkClass(object.id))));
    std::ranges::replace(own, ' ', '_');
    const std::string said = lowerOf(name.substr(0, name.rfind('_')));
    return said == Captured || said == (own.empty() ? Unlinked : own);
}

void MissionReader::checkKind(const FoundBuilding& building)
{
    if (isMadeName(building.name) && !isOfKind(building.name, *building.object))
    {
        note("The script uses the {} at {} as a different type of building, {}. The editor cannot read what it "
             "controls or does.",
             objectTypeName(building.object->id), placeName(*building.object), inQuotes(building.name));
    }
}

void MissionReader::placeBuildings()
{
    for (const FoundBuilding& building : _buildings)
    {
        EditorObject& object = *building.object;

        if (!isMadeName(building.name) && !building.name.empty() && building.name.size() <= MCMissionLimit::Name)
        {
            object.name = building.name;
        }

        checkKind(building);
        object.label = building.label;
        object.animation = building.animation;
        object.salvage = building.salvage;
        object.side = building.side.value_or(building.alignment.value_or(object.side));

        if (building.alignment.value_or(object.side) != object.side)
        {
            note("The script puts the {} at {} on two sides, {} and {}. Your copy uses {}.", objectTypeName(object.id),
                 placeName(object), sideInSentence(object.side), sideInSentence(*building.alignment),
                 sideInSentence(object.side));
            _noted.emplace("function init", std::format("#{}.alignment", _map.objectPartId(object)));
        }
    }

    for (const FoundBuilding& building : _buildings)
    {
        if (building.controlled.empty())
        {
            continue;
        }

        linkBuildings(_map, *building.object, building.controlled);
    }
}

std::string MissionReader::placeName(const EditorObject& object)
{
    return placeName(MCMapCell{.Col = object.cellCol, .Row = object.cellRow});
}

bool MissionReader::hasSide(const EditorObject& object) const
{
    const auto isIt = [&object](const FoundBuilding& building)
    { return std::ranges::contains(building.controlled, &object); };
    const MCMapCell at{.Col = object.cellCol, .Row = object.cellRow};
    const auto& buildings = _result.Mission.Buildings;
    const auto own = std::ranges::find(buildings, at, &MCMissionBuilding::At);
    return object.side == MCMapSide::Neutral || (own != buildings.end() && own->Side.has_value()) ||
           std::ranges::any_of(_buildings, isIt);
}

void MissionReader::noteLostLinks()
{
    for (const FoundBuilding& control : _buildings)
    {
        const MCMapCell at{.Col = control.object->cellCol, .Row = control.object->cellRow};
        const auto isIt = [&](const MCMissionBuilding& building)
        { return building.At == at && building.Controls.size() == control.controlled.size(); };

        if (!control.controlled.empty() && !std::ranges::any_of(_result.Mission.Buildings, isIt))
        {
            const EditorObject* const over = _map.objectCoveringCell(at.Col, at.Row);
            note("The {} at {} controls {}. Your copy will not have all of them: {}.",
                 objectTypeName(control.object->id), placeName(at),
                 counted(control.controlled.size(), "building", "buildings"),
                 over != nullptr && over != control.object
                     ? std::format("it stands under a {}", objectTypeName(over->id))
                     : std::string("some of them stand under another"));
        }
    }
}

void MissionReader::noteNotThere(const ScriptLine& line, std::string_view does)
{
    if (_map.isMatchMap())
    {
        note("At {}, the script {} a building that is not on the map: {}.", _script.placeOf(line), does,
             inQuotes(line.said));
    }
}

std::vector<EditorObject*> MissionReader::buildingsUnnamed() const
{
    std::set<const EditorObject*> known;
    std::vector<EditorObject*> unnamed;

    for (const FoundBuilding& building : _buildings)
    {
        known.insert(building.object);
        known.insert(building.controlled.begin(), building.controlled.end());
    }

    std::ranges::copy_if(_map.objects, std::back_inserter(unnamed), [&known](const EditorObject* object)
                         { return isMissionStructure(objectIdClass(object->id)) && !known.contains(object); });
    return unnamed;
}

void MissionReader::noteUnnamed()
{
    const std::vector<EditorObject*> unnamed = buildingsUnnamed();

    for (const EditorObject* const object : unnamed)
    {
        _unnamed.insert(_map.objectPartId(*object));
    }

    if (!unnamed.empty())
    {
        note("The script does not use {} on the map. The first is the {} at {}. Your copy adds each to the script.",
             counted(unnamed.size(), "building", "buildings"), objectTypeName(unnamed.front()->id),
             placeName(*unnamed.front()));
    }
}
