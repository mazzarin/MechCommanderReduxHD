#include "stdafx.h"
#include "abl/MCAblModule.h"
#include "abl/MCAblRoutineList.h"
#include "abl/MCAblRuntime.h"
#include "abl/MCAblSymbolTable.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "mission/MCScenario.h"
#include "object/MCMechWarrior.h"
#include "save/MCSaveFieldsParts.h"

// What the mission's scripts remember: each module's lasting variables and the eternals by the names the scripts give
// them (a function's own as "function.name"), arrays whole; the script timers as the time they have left.

namespace
{
    /// <summary>The script timers: the numbers a script may set (settimer).</summary>
    constexpr int16_t FirstScriptTimer = 7;
    constexpr int16_t LastScriptTimer = 14;

    /// <summary>The scalar an array holds in the end, whatever its dimensions.</summary>
    MCAblTypeId ScalarOf(const MCAblRuntime& abl, MCAblTypeId type)
    {
        while (abl.FormOf(type) == MCAblTypeForm::Array)
        {
            type = abl.Type(type).Array.ElementType;
        }

        return type;
    }

    /// <summary>A variable's values: one, or an array's all.</summary>
    template <typename T>
    void Values(MCSaveArchive& a, const std::string& name, MCAblRuntime& abl, MCAblAddress address, size_t count)
    {
        std::vector<T> values(count);
        const std::span<uint8_t> bytes = abl.Bytes(address);

        if (bytes.size() < count * sizeof(T))
        {
            return;
        }

        std::memcpy(values.data(), bytes.data(), count * sizeof(T));
        const bool had = !a.Reading() || a.Line(name).has_value();
        a.Value(name, values);

        // One whose size changed since the save: the battle's script isn't the one it was.
        if (values.size() != count)
        {
            a.Fail(name, "another size");
            return;
        }

        if (a.Reading() && had)
        {
            std::memcpy(bytes.data(), values.data(), count * sizeof(T));
        }
    }

    void Variable(MCSaveArchive& a, const std::string& name, MCAblRuntime& abl, const MCAblSymbol& variable,
                  MCAblAddress address)
    {
        const bool array = abl.FormOf(variable.Type) == MCAblTypeForm::Array;
        const MCAblTypeId scalar = ScalarOf(abl, variable.Type);
        const size_t bytes = scalar == MCAblTypeId::Char ? sizeof(int8_t) : sizeof(int32_t);
        const size_t count = array ? static_cast<size_t>(abl.Type(variable.Type).Size) / bytes : 1;
        const MCAblAddress at = array ? abl.Load<MCAblStackItem>(address).Address : address;

        switch (scalar)
        {
            case MCAblTypeId::Real:
            {
                Values<float>(a, name, abl, at, count);
                break;
            }
            case MCAblTypeId::Char:
            {
                Values<int8_t>(a, name, abl, at, count);
                break;
            }
            default:
            {
                Values<int32_t>(a, name, abl, at, count);
                break;
            }
        }
    }

    /// <summary>The variables of <paramref name="storage"/> in the symbols under <paramref name="root"/>.</summary>
    void Variables(MCSaveArchive& a, MCAblRuntime& abl, MCAblSymbolId root, MCAblStorage storage,
                   const std::string& prefix, const std::function<MCAblAddress(int32_t)>& item)
    {
        if (root == MCAblSymbolId::None)
        {
            return;
        }

        const MCAblSymbol& symbol = abl.Symbol(root);
        Variables(a, abl, symbol.Left, storage, prefix, item);

        if (symbol.Defn.Key == MCAblSymbolKind::Var && symbol.Defn.Info.Data.VarType == storage)
        {
            Variable(a, prefix + symbol.Name, abl, symbol, item(symbol.Defn.Info.Data.Offset));
        }
        else if (storage == MCAblStorage::Static &&
                 (symbol.Defn.Key == MCAblSymbolKind::Procedure || symbol.Defn.Key == MCAblSymbolKind::Function))
        {
            Variables(a, abl, symbol.Defn.Info.Routine.LocalSymTable, storage, prefix + symbol.Name + ".", item);
        }

        Variables(a, abl, symbol.Right, storage, prefix, item);
    }
}

auto MCSaveFields::Script(MCSaveArchive& a, MCAblModule& module) -> void
{
    Fields(a, module);
    MCAblRuntime& abl = *AblRuntime();
    const MCAblSymbol& symbol = abl.Symbol(module.Entry().Module);
    a.Within("Static",
             [&]
             {
                 Variables(a, abl, symbol.Defn.Info.Routine.LocalSymTable, MCAblStorage::Static, {},
                           [&module](int32_t offset)
                           { return module._StaticData + offset * static_cast<int32_t>(sizeof(MCAblStackItem)); });
             });
}

auto MCSaveFields::Scripts(MCSaveArchive& a) -> void
{
    MCAblRuntime& abl = *AblRuntime();

    if (a.Section("scripts"))
    {
        Fields(a, abl);
        a.Within("Eternal",
                 [&]
                 {
                     Variables(a, abl, abl.Symbols().GlobalScope(), MCAblStorage::Eternal, {},
                               [](int32_t offset) { return MCAblAddress::StackItem(offset); });
                 });
        std::span<float> globals = AblGlobalValues();
        a.Within("GlobalValue",
                 [&]
                 {
                     for (size_t i = 0; i < globals.size(); i++)
                     {
                         a.Value(std::to_string(i), globals[i]);
                     }
                 });
    }

    if (a.Section("script timers"))
    {
        Timers(a);
    }

    if (Scenario()->ScenarioBrain != nullptr && a.Section("script mission"))
    {
        Script(a, *Scenario()->ScenarioBrain);
    }

    for (const std::shared_ptr<MCAblModule>& library : abl.Libraries())
    {
        if (library != nullptr && a.Section("script library " + library->Entry().FileName))
        {
            Script(a, *library);
        }
    }

    for (uint32_t i = 1; i <= Scenario()->NumWarriors(); i++)
    {
        const std::shared_ptr<MCMechWarrior> warrior = Scenario()->Warrior(i);

        if (warrior == nullptr || !a.Section(std::format("script pilot {}", i)))
        {
            continue;
        }

        // A pilot out of the machine it fought in (a marine, a crew bailed out) has none.
        bool has = warrior->Brain != nullptr;
        a.Value("Has", has);

        if (!has)
        {
            warrior->Brain.reset();
        }
        else if (warrior->Brain != nullptr)
        {
            Script(a, *warrior->Brain);
        }
    }
}

auto MCSaveFields::Timers(MCSaveArchive& a) -> void
{
    // What is left of each, as the wall clock they count is another at a load.
    MCGuiTimerManager& timers = *GuiSystem().TimerManager;
    const uint32_t now = MCPort::Milliseconds();

    for (int16_t id = FirstScriptTimer; id <= LastScriptTimer; id++)
    {
        const std::string name = std::to_string(id);
        const std::shared_ptr<MCGuiTimer> timer = timers.GetTimer(GuiSystem(), id);
        std::optional<std::array<int32_t, 2>> left;

        if (a.Writing() && timer != nullptr && timer->EventType == MCScriptTimerEvent)
        {
            left = {static_cast<int32_t>(timer->LastTime + timer->Interval - now),
                    static_cast<int32_t>(timer->Interval)};
        }

        a.Value(name, left);

        if (!a.Reading())
        {
            continue;
        }

        timers.RemoveTimer(GuiSystem(), id);

        if (left.has_value())
        {
            const auto interval = static_cast<uint32_t>((*left)[1]);
            GuiSystem().AddTimer(GuiSystem().weak_from_this(), id, interval, MCScriptTimerEvent, 0, false);

            if (const std::shared_ptr<MCGuiTimer> set = timers.GetTimer(GuiSystem(), id))
            {
                set->LastTime = now + static_cast<uint32_t>((*left)[0]) - interval;
            }
        }
    }
}
