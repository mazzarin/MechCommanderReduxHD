#include "stdafx.h"
#include "UnitSettingsAction.h"
#include "EditorMap.h"
#include "MoverObject.h"
#include "UnitBrain.h"

#include <optional>
#include <tuple>
#include <utility>

namespace
{
    /// <summary>The step's name in the Edit menu.</summary>
    constexpr const char* STEP_NAME = "Unit Settings";

    /// <summary>The values that <see cref="UnitSettings"/> and a unit both have, but for the orders.</summary>
    template <typename Unit> auto valuesOf(Unit& unit)
    {
        return std::tie(unit.side, unit.rank, unit.paintScheme, unit.entryTime, unit.repairsAt, unit.focusFire,
                        unit.script, unit.pilotFile);
    }
}

UnitSettingsAction::UnitSettingsAction(EditorMap& map, MoverObject& unit, UnitSettings settings,
                                       std::unique_ptr<EditorAction> equipment)
    : EditorAction(STEP_NAME), _map(map), _of(unit), _settings(std::move(settings)), _equipment(std::move(equipment))
{
    swapWith(unit, _settings.side != unit.side ? map.referencesTo(unit) : LostReferences());
}

UnitSettingsAction::~UnitSettingsAction() = default;

void UnitSettingsAction::swapWith(MoverObject& unit, const LostReferences& lost)
{
    if (_settings.side != unit.side)
    {
        TakenReferences taken;
        taken.take(_map, lost);
        _references.putBack(_map);
        _references = std::move(taken);
    }

    auto mine = valuesOf(_settings);
    auto its = valuesOf(unit);
    mine.swap(its);
    UnitBrain* const kept = _settings.orders.release();
    _settings.orders.reset(std::exchange(unit.brain, kept));
}

bool UnitSettingsAction::redo()
{
    refusal.Empty();

    if (const MCOptionalRef<EditorObject> found = _of.findOn(_map); found.has_value())
    {
        auto& unit = static_cast<MoverObject&>(found->get());
        std::optional<LostReferences> lost = LostReferences();

        if (_settings.side != unit.side)
        {
            // EB-220 (fixed): one about the unit on the side it leaves goes, and its place counts as free.
            if (!TakenReferences::haveRoom(_map, {&_references}, _map.referencesTo(unit).objectives, refusal))
            {
                return false;
            }

            lost = _map.askToChangeSide(unit);
        }

        if (!lost.has_value())
        {
            return false;
        }

        swapWith(unit, *lost);
    }

    return _equipment == nullptr || _equipment->redo();
}

bool UnitSettingsAction::undo()
{
    return redo();
}

std::unique_ptr<UnitSettingsAction> giveUnitSettings(EditorMap& map, MoverObject& unit, UnitSettings settings,
                                                     std::unique_ptr<EditorAction> equipment)
{
    if (equipment == nullptr && valuesOf(settings) == valuesOf(unit) && settings.orders->equals(*unit.brain))
    {
        return nullptr;
    }

    return std::make_unique<UnitSettingsAction>(map, unit, std::move(settings), std::move(equipment));
}
