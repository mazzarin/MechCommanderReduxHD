#pragma once

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataTypeRegister.h>
#include <RmlUi/Core/DataVariable.h>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

/// <summary>
/// Port-only (SPEC-menus.md, "Models and views"): the one way a remade screen shows a model, as RmlUi's data bindings:
/// the model's values and lists at the binding's top level (RmlUi sees a change only there), each named for the
/// screen's document (<c>{{status}}</c>, <c>data-for="game : games"</c>, <c>data-value="volume"</c>), and its actions
/// (<c>data-event-click="pick(i)"</c>). The view never holds the game's state: the screen copies its model's values into
/// what is bound here and says what changed (<see cref="Changed"/>).
/// </summary>
/// <remarks>
/// Made before the screen's document is read (MCRmlScreen::MakeModels), so the document binds to it; what is bound
/// outlives it (the screen's members). Its destructor takes it out of its context.
/// </remarks>
class MCRmlModel
{
public:
    /// <summary>A model named <paramref name="name"/> in <paramref name="context"/> (none when the name is taken).</summary>
    MCRmlModel(Rml::Context& context, std::string name)
        : _Context(context), _Name(std::move(name)), _Constructor(context.CreateDataModel(_Name))
    {
        if (_Constructor)
        {
            _Handle = _Constructor.GetModelHandle();
            _Made = true;
        }
    }

    ~MCRmlModel()
    {
        if (_Made)
        {
            _Context.RemoveDataModel(_Name);
        }
    }

    MCRmlModel(const MCRmlModel&) = delete;
    MCRmlModel& operator=(const MCRmlModel&) = delete;

    /// <summary>Whether the model was made (its name not taken).</summary>
    explicit operator bool() const { return _Made; }

    /// <summary>The value <paramref name="value"/> bound as <paramref name="name"/> (a number, a word, a flag).</summary>
    template <typename T> bool Value(const std::string& name, T& value)
    {
        return _Constructor && _Constructor.Bind(name, &value) && Named(name);
    }

    /// <summary>
    /// The list <paramref name="rows"/> bound as <paramref name="name"/>, each row's <paramref name="fields"/> named for
    /// the document (<c>{"name", &amp;MCGame::Name}</c>).
    /// </summary>
    /// <remarks>
    /// RmlUi keeps one register of types for a context, shared by its models: a row type another list or screen has
    /// declared (LAN's games and INTERNET's) is used as declared then, its fields named the same.
    /// </remarks>
    template <typename Row, typename... Fields>
    bool List(const std::string& name, std::vector<Row>& rows, std::pair<const char*, Fields Row::*>... fields)
    {
        return Declare<Row>(fields...) && _Constructor.Bind(name, &rows) && Named(name);
    }

    /// <summary>
    /// Port-only (Redux HD): <see cref="List"/>'s list, its views told of a change by <see cref="Changed()"/> only when it
    /// differs from what they were last told of (a copy kept here, its rows compared whole by their type's ==): a long
    /// list of rows (PURCHASING's store, the 'MECH BAY's force) whose screen changed something else, or shows another
    /// tab, has none of its rows' views run again (each a few microseconds, thousands of them on the Mac's M4 Pro).
    /// </summary>
    template <typename Row, typename... Fields>
    bool ComparedList(const std::string& name, std::vector<Row>& rows, std::pair<const char*, Fields Row::*>... fields)
    {
        if (!Declare<Row>(fields...) || !_Constructor.Bind(name, &rows))
        {
            return false;
        }

        _Compared.push_back(MCCompared{.Name = name,
                                       .Differs = [&rows, told = rows]() mutable
                                       {
                                           if (rows == told)
                                           {
                                               return false;
                                           }

                                           told = rows;
                                           return true;
                                       }});
        return true;
    }

    /// <summary>
    /// A row type and a list of it declared without binding one (<paramref name="fields"/> named as <see cref="List"/>
    /// names them): a row's own list's rows (a unit row's payload groups, their parts), declared before the type that
    /// holds them, as RmlUi registers a member's type before its owner's.
    /// </summary>
    template <typename Row, typename... Fields> bool Declare(std::pair<const char*, Fields Row::*>... fields)
    {
        if (!_Constructor)
        {
            return false;
        }

        // RmlUi's API takes the register and definitions by pointer.
        Rml::DataTypeRegister& types = *_Constructor.GetDataTypeRegister();
        auto declared = Rml::MakeUnique<Rml::StructDefinition>();
        Rml::StructDefinition& row = *declared;

        if (types.RegisterDefinition(Rml::Family<Row>::Id(), std::move(declared)))
        {
            Rml::StructHandle<Row> members(&types, &row);
            (members.RegisterMember(fields.first, fields.second), ...);
        }

        Rml::VariableDefinition* const rowType = types.GetDefinition<Row>();

        if (rowType == nullptr)
        {
            return false;
        }

        types.RegisterDefinition(Rml::Family<std::vector<Row>>::Id(),
                                 Rml::MakeUnique<Rml::ArrayDefinition<std::vector<Row>>>(rowType));
        return true;
    }

    /// <summary>The action <paramref name="name"/>, called with the document's arguments (a row's index, say).</summary>
    bool Event(const std::string& name, std::function<void(const Rml::VariantList& arguments)> act)
    {
        return _Constructor && _Constructor.BindEventCallback(
                                   name, [act = std::move(act)](Rml::DataModelHandle, Rml::Event&,
                                                                const Rml::VariantList& arguments) { act(arguments); });
    }

    /// <summary>What is bound as <paramref name="name"/> changed: its views are made again on the next frame.</summary>
    void Changed(const std::string& name)
    {
        if (!_Handle)
        {
            return;
        }

        // A compared list's copy kept as its views are told now.
        if (const auto compared = std::ranges::find(_Compared, name, &MCCompared::Name); compared != _Compared.end())
        {
            compared->Differs();
        }

        _Handle.DirtyVariable(name);
    }

    /// <summary>
    /// Bound value <paramref name="value"/> (bound as <paramref name="name"/>) set to <paramref name="now"/>, its views
    /// told only when it differs.
    /// </summary>
    template <typename T> void Keep(const std::string& name, T& value, T now)
    {
        if (value == now)
        {
            return;
        }

        value = std::move(now);
        Changed(name);
    }

    /// <summary>Everything bound changed: a compared list (<see cref="ComparedList"/>) only if it differs.</summary>
    void Changed()
    {
        if (!_Handle)
        {
            return;
        }

        if (_Compared.empty())
        {
            _Handle.DirtyAllVariables();
            return;
        }

        for (const std::string& name : _Names)
        {
            _Handle.DirtyVariable(name);
        }

        for (MCCompared& compared : _Compared)
        {
            if (compared.Differs())
            {
                _Handle.DirtyVariable(compared.Name);
            }
        }
    }

private:
    /// <summary>A compared list: its name, and whether it differs from its copy (the copy then made again).</summary>
    struct MCCompared
    {
        std::string Name;
        std::function<bool()> Differs;
    };

    /// <summary>A plain value or list bound as <paramref name="name"/> (<see cref="Changed()"/> tells all of them).</summary>
    bool Named(const std::string& name)
    {
        _Names.push_back(name);
        return true;
    }

    Rml::Context& _Context;
    std::string _Name;
    Rml::DataModelConstructor _Constructor;
    Rml::DataModelHandle _Handle;
    bool _Made = false;
    std::vector<std::string> _Names;
    std::vector<MCCompared> _Compared;
};
