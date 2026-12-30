#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "EditorAction.h"
#include "ObjectSettingsAction.h"
#include "mission/MCMissionForce.h"

class MoverObject;
class SingleMap;

// Port-only (Redux HD): the undo records of a mission's own force, shop and equipment (MissionForce.h).

/// <summary>A new starting force or shop of a solo mission: the one before, swapped in and out.</summary>
class SoloStartAction : public EditorAction
{
public:
    /// <summary>An action named <paramref name="name"/> that keeps what <paramref name="map"/> has before the change.</summary>
    SoloStartAction(const std::string& name, SingleMap& map);

    bool redo() override;
    bool undo() override;

private:
    SingleMap& _map;
    MCMissionForce _force;
    MCMissionShop _shop;
};

/// <summary>
/// Gives <paramref name="map"/> the starting force <paramref name="force"/> and the shop <paramref name="shop"/>: one step
/// to undo, named <paramref name="name"/>, or none when neither is new.
/// </summary>
std::unique_ptr<SoloStartAction> startSolo(const std::string& name, SingleMap& map, const MCMissionForce& force,
                                           const MCMissionShop& shop);

/// <summary>
/// The new equipment of some of a map's units: what each had, swapped in and out with the variant it was for, which may
/// have changed with it.
/// </summary>
class EquipmentAction : public EditorAction
{
public:
    /// <summary>An action that keeps the equipment <paramref name="units"/> have before the change.</summary>
    EquipmentAction(const std::string& name, EditorMap& map, const std::vector<MoverObject*>& units);

    bool redo() override;
    bool undo() override;

private:
    struct Unit
    {
        ObjectPlace of;
        std::optional<std::vector<MCNamedCount>> equipment;
        /// <summary>MoverObject::unitFile, which goes with a change: it has weapons of its own.</summary>
        std::string unitFile;
        int32_t body = 0;
        /// <summary>A 'Mech's variant; none for a vehicle.</summary>
        std::optional<int32_t> variant;
    };

    EditorMap& _map;
    std::vector<Unit> _units;
};

/// <summary>
/// Gives <paramref name="units"/> <paramref name="equipment"/>, and <paramref name="unit"/> the variant
/// <paramref name="variant"/>, none for a vehicle: one step to undo, named <paramref name="name"/>, or none when neither
/// is new. A variant alone is a step too: undoing the equipment it came after would take it back otherwise.
/// </summary>
std::unique_ptr<EquipmentAction> equipUnits(const std::string& name, EditorMap& map,
                                            const std::vector<MoverObject*>& units,
                                            const std::optional<std::vector<MCNamedCount>>& equipment,
                                            MoverObject& unit, std::optional<int32_t> variant);
