#include "stdafx.h"
#include "abl/MCAblModule.h"
#include "abl/MCAblRoutineList.h"
#include "abl/MCAblRuntime.h"
#include "abl/MCAblSymbolTable.h"
#include "gui/MCGuiSystem.h"
#include "gui/MCGuiTimerManager.h"
#include "mission/MCScenario.h"
#include "object/MCMechWarrior.h"
#include "save/MCBattleSave.h"
#include "save/MCSaveFieldsParts.h"

// What the mission's scripts remember: each module's lasting variables and the eternals by the names the scripts give
// them (a function's own as "function.name"), arrays whole; and the timers the scripts and the objectives run.

namespace
{
    /// <summary>A timer of the battle's: its number, its event, how long it runs and when it began.</summary>
    using MCSavedTimer = std::array<int32_t, 4>;

    /// <summary>
    /// A script's timer that OB-319 (fixed) gave a number of its own (MCAblScanner's Slips), <see cref="Own"/>. How long
    /// it runs tells it from the other timer of its old number, <see cref="Shared"/>, which the script runs for longer:
    /// under that number only a battle saved before, by 0.9.5 or older, has one so long.
    /// </summary>
    struct MCOwnTimer
    {
        std::string_view Script;
        int32_t Shared;
        int32_t Own;
        int32_t Interval;
    };

    /// <summary>The turrets' 70 seconds without power in MIS0301, and in RIZZ0301, made from it; its ambush's are 135.</summary>
    constexpr auto OwnTimers = std::to_array<MCOwnTimer>({
        {"mis0301.abl", 7, 8, 70000},
        {"rizz0301.abl", 7, 8, 70000},
    });

    /// <summary>The timers an older battle of <paramref name="script"/>'s saved, by the numbers it has for them now.</summary>
    void NumberAsNow(std::vector<MCSavedTimer>& saved, std::string_view script)
    {
        // Its file's whole name: another mission's may end with it (a fan's XMIS0301), whose timers are its own.
        const std::string_view name = script.substr(script.find_last_of("\\/") + 1);

        for (const MCOwnTimer& timer : OwnTimers)
        {
            if (name != timer.Script)
            {
                continue;
            }

            for (auto& [id, event, interval, began] : saved)
            {
                if (event == MCScriptTimerEvent && id == timer.Shared && interval == timer.Interval)
                {
                    id = timer.Own;
                }
            }
        }
    }

    bool IsBattles(int32_t event)
    {
        return event == MCScriptTimerEvent || event == MCObjectiveTimerEvent;
    }

    /// <summary>The battle's timers running, in the manager's order; a script's as long before <paramref name="now"/>.</summary>
    std::vector<MCSavedTimer> RunningTimers(uint32_t now)
    {
        MCGuiTimerManager& timers = *GuiSystem().TimerManager;
        std::vector<MCSavedTimer> running;

        for (int32_t i = 0; i < timers.NumTimers(); i++)
        {
            const MCGuiTimer& timer = *timers.GetTimer(i);

            if (IsBattles(timer.EventType))
            {
                const uint32_t clock = timer.EventType == MCScriptTimerEvent ? now : 0;
                running.push_back({timer.Id, timer.EventType, static_cast<int32_t>(timer.Interval),
                                   static_cast<int32_t>(timer.LastTime - clock)});
            }
        }

        return running;
    }

    /// <summary>The battle's timers as <paramref name="wanted"/> has them, whatever ran.</summary>
    /// <returns>The first that can't be one of the battle's: those after it aren't put back.</returns>
    std::optional<MCSavedTimer> PutTimers(const std::vector<MCSavedTimer>& wanted, uint32_t now)
    {
        MCGuiTimerManager& timers = *GuiSystem().TimerManager;

        for (const auto& [id, event, interval, began] : RunningTimers(now))
        {
            timers.RemoveTimer(GuiSystem(), static_cast<int16_t>(id));
        }

        for (const MCSavedTimer& timer : wanted)
        {
            const auto& [id, event, interval, began] = timer;

            if (!IsBattles(event) || !std::in_range<int16_t>(id))
            {
                return timer;
            }

            // (The last in the manager's order, not the one by its number: a script that sets a timer again has both
            // run.)
            GuiSystem().AddTimer(GuiSystem().weak_from_this(), static_cast<int16_t>(id), interval, event, 0,
                                 event == MCObjectiveTimerEvent);
            timers.GetTimer(timers.NumTimers() - 1)->LastTime =
                static_cast<uint32_t>(began) + (event == MCScriptTimerEvent ? now : 0);
        }

        return std::nullopt;
    }

    /// <summary>The scalar an array holds in the end, whatever its dimensions.</summary>
    MCAblTypeId ScalarOf(const MCAblRuntime& abl, MCAblTypeId type)
    {
        while (abl.FormOf(type) == MCAblTypeForm::Array)
        {
            type = abl.Type(type).Array.ElementType;
        }

        return type;
    }

    /// <summary>
    /// A variable's type as its line tells it, an array's with each of its dimensions ("integer[2][3]"): one of another
    /// type since isn't read as this one.
    /// </summary>
    std::string TypeName(const MCAblRuntime& abl, MCAblTypeId type)
    {
        std::string dimensions;

        for (; abl.FormOf(type) == MCAblTypeForm::Array; type = abl.Type(type).Array.ElementType)
        {
            dimensions += std::format("[{}]", abl.Type(type).Array.ElementCount);
        }

        const std::string_view scalar = type == MCAblTypeId::Real      ? "real"
                                        : type == MCAblTypeId::Char    ? "char"
                                        : type == MCAblTypeId::Boolean ? "boolean"
                                                                       : "integer";
        return std::format("{}{}", scalar, dimensions);
    }

    /// <summary>A variable's values: one, or an array's all.</summary>
    template <typename T>
    void Values(MCSaveArchive& a, const std::string& name, const std::string& type, MCAblRuntime& abl,
                MCAblAddress address, size_t count)
    {
        std::vector<T> values(count);
        const std::span<uint8_t> bytes = abl.Bytes(address);

        if (bytes.size() < count * sizeof(T))
        {
            return;
        }

        std::memcpy(values.data(), bytes.data(), count * sizeof(T));
        const bool had = !a.Reading() || a.Line(name).has_value();
        std::string saved = type;
        a.Value(name + ":type", saved);

        if (saved != type)
        {
            a.Fail(MCSaveFault::OtherType, name, "another type");
            return;
        }

        a.Value(name, values);

        // One whose size changed since the save: the battle's script isn't the one it was.
        if (values.size() != count)
        {
            a.Fail(MCSaveFault::OtherSize, name, "another size");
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
        const std::string type = TypeName(abl, variable.Type);

        switch (scalar)
        {
            case MCAblTypeId::Real:
            {
                Values<float>(a, name, type, abl, at, count);
                break;
            }
            case MCAblTypeId::Char:
            {
                Values<int8_t>(a, name, type, abl, at, count);
                break;
            }
            default:
            {
                Values<int32_t>(a, name, type, abl, at, count);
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
    // In the manager's order, as two due in one turn go off in it. A script's counts the wall clock, which is another at
    // a load and stands still in a pause: it began so long before now. An objective's counts the mission's time, saved
    // as it is.
    MCGuiTimerManager& timers = *GuiSystem().TimerManager;
    std::vector<MCSavedTimer> saved = RunningTimers(timers.ScriptClock());
    a.Value("Timers", saved);

    if (!a.Reading())
    {
        return;
    }

    if (Scenario()->ScenarioBrain != nullptr)
    {
        NumberAsNow(saved, Scenario()->ScenarioBrain->Entry().FileName);
    }

    // Until the battle opens (MCMission::EnterSaved): the loading screen's time isn't theirs.
    timers.HoldScripts();

    if (const std::optional<MCSavedTimer> wrong = PutTimers(saved, timers.ScriptClock()); wrong.has_value())
    {
        a.Fail(MCSaveFault::Timer, "Timers", std::format("timer {} of event {}", (*wrong)[0], (*wrong)[1]));
    }
}

MCScriptsAside::MCScriptsAside()
    : _Globals(AblGlobalValues().begin(), AblGlobalValues().end()), _Timers(RunningTimers(0))
{
}

auto MCScriptsAside::PutBack() const -> void
{
    std::ranges::copy(_Globals, AblGlobalValues().begin());

    if (PutTimers(_Timers, 0).has_value())
    {
        SDL_Log("A battle refused: the timers before it aren't all put back");
    }
}
