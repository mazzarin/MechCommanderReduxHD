#include "stdafx.h"
#include "ParameterEdit.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorText.h"
#include "ObjectLibrary.h"
#include "mission/MCMissionSource.h"
#include "resource.h"

namespace
{
    /// <summary>A place's text and a number's.</summary>
    constexpr char POINT_FORMAT[] = "(%ld, %ld)";
    constexpr char NUMBER_FORMAT[] = "%ld";
    constexpr int32_t DIRECTION_COUNT = 8;

    CString pointText(const POINT& point)
    {
        CString text;
        text.Format(POINT_FORMAT, static_cast<long>(point.x), static_cast<long>(point.y));
        return text;
    }
}

std::unique_ptr<ParameterEdit> ParameterEdit::make(Parameter& parameter, int32_t filter)
{
    switch (parameter.type)
    {
        case PARAMETER_STRUCTURE:
        case PARAMETER_UNIT:
            return std::make_unique<TargetEdit>(static_cast<TargetParameter&>(parameter), filter);
        case PARAMETER_AREA:
            return std::make_unique<AreaEdit>(static_cast<AreaParameter&>(parameter));
        case PARAMETER_NUMBER:
            return std::make_unique<NumberEdit>(static_cast<NumberParameter&>(parameter));
        case PARAMETER_PATH:
            return std::make_unique<PathEdit>(static_cast<PathParameter&>(parameter));
        case PARAMETER_BOOL:
            return std::make_unique<BoolEdit>(static_cast<BoolParameter&>(parameter));
        case PARAMETER_DIRECTION:
            return std::make_unique<DirectionEdit>(static_cast<DirectionParameter&>(parameter));
        default:
            return nullptr;
    }
}

CString AreaEdit::text() const
{
    return _centre.x != -1 ? pointText(_centre) : CString();
}

void AreaEdit::setPicked(const MapPick& pick)
{
    // EB-204 fixed: the original takes a pick given up as the point (-1, -1).
    if (!pick.isNothing())
    {
        _centre = pick.point;
    }
}

bool AreaEdit::save([[maybe_unused]] EditorMap& map)
{
    if (_centre.x == -1 && _centre.y == -1)
    {
        return false;
    }

    _area.x = static_cast<int32_t>(_centre.x);
    _area.y = static_cast<int32_t>(_centre.y);
    return true;
}

NumberEdit::NumberEdit(NumberParameter& number) : ParameterEdit(number, Kind::Number), _number(number)
{
    _text.Format(NUMBER_FORMAT, number.value);
}

bool NumberEdit::save([[maybe_unused]] EditorMap& map)
{
    if (!_text.IsEmpty())
    {
        // Port: one over what a mission's text can have is the most, in the map's script too. Its save took what is left of
        // a larger one in 32 bits.
        _number.value =
            _text == resourceText(IDS_ALL) ? PARAMETER_ALL : typedNumber(_text, MCMissionLimit::DelaySeconds);
    }

    return true;
}

PathEdit::PathEdit(PathParameter& path) : ParameterEdit(path, Kind::Pick), _path(path)
{
    for (const LocationParameter& point : path.points)
    {
        _points.push_back({point.x, point.y});
    }
}

CString PathEdit::text() const
{
    CString text;

    for (const POINT& point : _points)
    {
        text += pointText(point);
    }

    return text;
}

void PathEdit::setPicked(const MapPick& pick)
{
    if (!pick.isNothing())
    {
        _points = pick.path;
    }
}

bool PathEdit::save([[maybe_unused]] EditorMap& map)
{
    _path.points.clear();

    for (const POINT& point : _points)
    {
        LocationParameter location;
        location.x = static_cast<int32_t>(point.x);
        location.y = static_cast<int32_t>(point.y);
        _path.points.push_back(location);
    }

    return true;
}

TargetEdit::TargetEdit(TargetParameter& target, int32_t filter, bool either)
    : ParameterEdit(target, Kind::Pick)
    , _target(target)
    , _filter(filter)
    , _either(either)
    , _cell{target.cellCol, target.cellRow}
    , _objectId(target.objectId)
{
}

CString TargetEdit::text() const
{
    return hasTarget() ? CString(targetName(static_cast<uint32_t>(_objectId))) : CString();
}

int32_t TargetEdit::pickMode() const
{
    // A structure target picks a structure, a unit target a unit.
    const int32_t own = _target.structure ? PICK_STRUCTURE : PICK_UNIT;
    return (_either ? PICK_UNIT_OR_STRUCTURE : own) | _filter << PICK_FILTER_SHIFT;
}

void TargetEdit::setPicked(const MapPick& pick)
{
    // EB-204 fixed: the original empties the field for a pick given up.
    if (!pick.isNothing())
    {
        _cell = pick.point;
        _objectId = static_cast<int32_t>(pick.objectId);
    }
}

void TargetEdit::clear()
{
    ParameterEdit::clear();
    _cell = {-1, -1};
    _objectId = -1;
}

bool TargetEdit::save(EditorMap& map)
{
    if (_either && hasTarget())
    {
        _target.structure = !isMoverClass(objectIdClass(static_cast<uint32_t>(_objectId)));
    }

    const auto col = static_cast<int32_t>(_cell.x);
    const auto row = static_cast<int32_t>(_cell.y);

    if (isWallTargetId(static_cast<uint32_t>(_objectId)))
    {
        _target.cellCol = col;
        _target.cellRow = row;
        _target.objectId = _objectId;
    }
    else if (const EditorObject* object = map.objectAt(col, row); object != nullptr)
    {
        _target.cellCol = object->cellCol;
        _target.cellRow = object->cellRow;
        _target.objectId = _objectId;
    }
    else
    {
        _target.reset();
    }

    return true;
}

bool BoolEdit::save([[maybe_unused]] EditorMap& map)
{
    _value.value = _isChecked;
    return true;
}

DirectionEdit::DirectionEdit(DirectionParameter& direction)
    : ParameterEdit(direction, Kind::Choice)
    , _direction(direction)
    , _chosen(MCEscortDirection::Of(static_cast<int32_t>(direction.value)))
{
}

std::vector<CString> DirectionEdit::choices() const
{
    std::vector<CString> names;

    for (UINT i = 0; i < DIRECTION_COUNT; i++)
    {
        names.push_back(resourceText(IDS_NORTH + i));
    }

    return names;
}

bool DirectionEdit::save([[maybe_unused]] EditorMap& map)
{
    // One left as it is keeps its number, 1998's a few degrees off straight ahead.
    if (_chosen != MCEscortDirection::Of(static_cast<int32_t>(_direction.value)))
    {
        _direction.value = MCEscortDirection::Sides[static_cast<size_t>(_chosen)];
    }

    return true;
}
