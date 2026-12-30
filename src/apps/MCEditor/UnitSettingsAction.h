#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "EditorAction.h"
#include "ObjectSettingsAction.h"
#include "TakenReferences.h"

class EditorMap;
class MoverObject;
class UnitBrain;

/// <summary>
/// Port-only (Redux HD): what a unit's settings give it, by MoverObject's names, but for its variant and equipment
/// (EquipmentAction), which other units may get with it.
/// </summary>
struct UnitSettings
{
    int32_t side = 0;
    int32_t rank = 0;
    int32_t paintScheme = 0;
    int32_t entryTime = 0;
    int32_t repairsAt = 0;
    bool focusFire = false;
    std::string script;
    std::string pilotFile;
    std::unique_ptr<UnitBrain> orders;
};

/// <summary>
/// Port-only (Redux HD): a unit's new settings, with what referred to it on the side it had, and its variant and equipment:
/// one step, all of it swapped in and out.
/// </summary>
class UnitSettingsAction : public EditorAction
{
public:
    /// <summary>
    /// Gives <paramref name="unit"/> <paramref name="settings"/> and keeps what it had. With another side, what refers to it
    /// goes. <paramref name="equipment"/> is done already; null for none.
    /// </summary>
    UnitSettingsAction(EditorMap& map, MoverObject& unit, UnitSettings settings,
                       std::unique_ptr<EditorAction> equipment);
    ~UnitSettingsAction() override;

    /// <summary>
    /// Swaps the settings again. With another side, it asks about what refers to the unit now, as the settings do: after a No,
    /// or when an objective that comes back has no room, nothing is changed.
    /// </summary>
    bool redo() override;
    bool undo() override;

private:
    /// <summary>
    /// Swaps the settings with <paramref name="unit"/>'s, and on another side what refers to it, which is
    /// <paramref name="lost"/>, with what is kept.
    /// </summary>
    void swapWith(MoverObject& unit, const LostReferences& lost);

    EditorMap& _map;
    ObjectPlace _of;
    UnitSettings _settings;
    TakenReferences _references;
    std::unique_ptr<EditorAction> _equipment;
};

/// <summary>
/// Gives <paramref name="unit"/> <paramref name="settings"/>: one step to undo with <paramref name="equipment"/>, a step done
/// already or null, or none when nothing is another than it was.
/// </summary>
std::unique_ptr<UnitSettingsAction> giveUnitSettings(EditorMap& map, MoverObject& unit, UnitSettings settings,
                                                     std::unique_ptr<EditorAction> equipment);
