#pragma once

#include "MapPickTool.h"
#include "Parameter.h"

#include <memory>
#include <vector>

class EditorMap;

// Port-only (Redux HD): the values of an order or an objective as their fields in a box change them, apart from the
// windows: ParameterFields.h's fields are Windows', window/BoxFields.h's the other systems'. A value itself changes as it's
// saved, so that a box's Cancel leaves it as it was.

/// <summary>A value being edited.</summary>
class ParameterEdit
{
public:
    /// <summary>What the value's field is.</summary>
    enum class Kind : uint8_t
    {
        /// <summary>What was picked on the map, and a button to pick it.</summary>
        Pick,
        Number,
        Check,
        /// <summary>One of <see cref="choices"/>.</summary>
        Choice,
    };

    ParameterEdit(Parameter& parameter, Kind kind) : _parameter(parameter), _kind(kind) {}
    virtual ~ParameterEdit() = default;

    /// <summary>The edit of <paramref name="parameter"/>, a target's picked by <paramref name="filter"/>.</summary>
    /// <returns>Null for a kind that has no field.</returns>
    static std::unique_ptr<ParameterEdit> make(Parameter& parameter, int32_t filter);

    Kind kind() const { return _kind; }
    const CString& name() const { return _parameter.name; }
    /// <summary>What the field says: what was picked, or the number.</summary>
    virtual CString text() const { return {}; }
    /// <summary>Takes a number as it's typed.</summary>
    virtual void setText([[maybe_unused]] const CString& typed) {}
    /// <summary>What to pick on the map (<see cref="MapPickTool"/>).</summary>
    virtual int32_t pickMode() const { return PICK_LOCATION; }
    /// <summary>Takes what was picked; one given up leaves what there was.</summary>
    virtual void setPicked([[maybe_unused]] const MapPick& pick) {}
    virtual std::vector<CString> choices() const { return {}; }
    /// <summary>The choice's place, or whether the box is checked.</summary>
    virtual int32_t chosen() const { return 0; }
    virtual void choose([[maybe_unused]] int32_t choice) {}
    /// <summary>A right click in the field.</summary>
    virtual void clear() { _parameter.reset(); }
    /// <summary>Puts what the field has in the value.</summary>
    /// <returns>Whether the field has a value.</returns>
    virtual bool save(EditorMap& map) = 0;

private:
    Parameter& _parameter;
    Kind _kind;
};

/// <summary>An area's centre.</summary>
class AreaEdit final : public ParameterEdit
{
public:
    explicit AreaEdit(AreaParameter& area) : ParameterEdit(area, Kind::Pick), _area(area), _centre{area.x, area.y} {}

    CString text() const override;
    void setPicked(const MapPick& pick) override;
    /// <returns>false when no centre was picked.</returns>
    /// <remarks>
    /// Port: the original puts the flag on the map here too; it goes with the objective (<see cref="putObjectives"/>).
    /// </remarks>
    bool save(EditorMap& map) override;

private:
    AreaParameter& _area;
    POINT _centre;
};

/// <summary>A number, typed.</summary>
class NumberEdit final : public ParameterEdit
{
public:
    /// <remarks>Original behaviour: "All" is shown as its number.</remarks>
    explicit NumberEdit(NumberParameter& number);

    CString text() const override { return _text; }
    void setText(const CString& typed) override { _text = typed; }
    /// <summary>Takes "All" or a number; an empty field leaves the value.</summary>
    bool save(EditorMap& map) override;

private:
    NumberParameter& _number;
    CString _text;
};

/// <summary>A path's points.</summary>
class PathEdit final : public ParameterEdit
{
public:
    explicit PathEdit(PathParameter& path);

    CString text() const override;
    int32_t pickMode() const override { return PICK_PATH; }
    void setPicked(const MapPick& pick) override;
    bool save(EditorMap& map) override;

private:
    PathParameter& _path;
    std::vector<POINT> _points;
};

/// <summary>A target: a unit or a structure that meets a filter (MapPickFilter).</summary>
class TargetEdit final : public ParameterEdit
{
public:
    /// <summary>
    /// An edit of <paramref name="target"/>, of either kind when <paramref name="either"/>, not the target's own alone.
    /// </summary>
    TargetEdit(TargetParameter& target, int32_t filter, bool either = false);

    CString text() const override;
    int32_t pickMode() const override;
    void setPicked(const MapPick& pick) override;
    void clear() override;
    /// <summary>
    /// Takes the object on the picked cell (or the mover one cell down-right) as the target; none unsets it.
    /// </summary>
    bool save(EditorMap& map) override;

    bool hasTarget() const { return _objectId != -1; }

private:
    TargetParameter& _target;
    int32_t _filter;
    bool _either;
    /// <summary>The cell and object id picked; -1 for none.</summary>
    POINT _cell;
    int32_t _objectId;
};

/// <summary>A yes/no value.</summary>
class BoolEdit final : public ParameterEdit
{
public:
    explicit BoolEdit(BoolParameter& value) : ParameterEdit(value, Kind::Check), _value(value), _isChecked(value.value)
    {
    }

    int32_t chosen() const override { return _isChecked ? 1 : 0; }
    void choose(int32_t choice) override { _isChecked = choice != 0; }
    bool save(EditorMap& map) override;

private:
    BoolParameter& _value;
    bool _isChecked;
};

/// <summary>One of the eight directions, ahead first and round by the right.</summary>
class DirectionEdit final : public ParameterEdit
{
public:
    explicit DirectionEdit(DirectionParameter& direction);

    std::vector<CString> choices() const override;
    int32_t chosen() const override { return _chosen; }
    void choose(int32_t choice) override { _chosen = choice; }
    bool save(EditorMap& map) override;

private:
    DirectionParameter& _direction;
    int32_t _chosen;
};
