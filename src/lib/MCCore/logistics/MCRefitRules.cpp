// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "logistics/MCRefitRules.h"

#include <algorithm>
#include <ranges>

namespace
{
    /// <summary>The part of a unit's tonnage its frame weighs.</summary>
    constexpr float FrameShare = 0.1f;

    /// <summary>
    /// The form of the component in a slot. An empty slot holds 0xff, one past the 255 components; the original read the
    /// form from past the end of the table there. The port gives Simple.
    /// </summary>
    MCComponentForm SlotForm(MCRefitRules::MCComponents components, uint8_t masterID)
    {
        return masterID < components.size() && masterID != MCRefitRules::EmptySlot ? components[masterID].Form
                                                                                   : MCComponentForm::Simple;
    }
}

bool MCRefitRules::IsWeapon(MCComponentForm form)
{
    return form == MCComponentForm::WeaponEnergy || form == MCComponentForm::WeaponBallistic ||
           form == MCComponentForm::WeaponMissile;
}

bool MCRefitRules::IsEquipment(MCComponentForm form)
{
    return form == MCComponentForm::Sensor || form == MCComponentForm::Ecm || form == MCComponentForm::Probe;
}

bool MCRefitRules::UsesAmmo(MCComponentForm form)
{
    return form == MCComponentForm::WeaponBallistic || form == MCComponentForm::WeaponMissile;
}

bool MCRefitRules::InPayload(MCComponentForm form)
{
    return IsWeapon(form) || form == MCComponentForm::Ammo || IsEquipment(form) || form == MCComponentForm::Jammer;
}

float MCRefitRules::FittedTons(MCComponents components, uint8_t masterID)
{
    const MCMasterComponent& component = components[masterID];
    return UsesAmmo(component.Form) ? components[component.AmmoMasterId].Tonnage + component.Tonnage
                                    : component.Tonnage;
}

float MCRefitRules::FrameTons(float tonnage, float armorTonnage, float engineTonnage)
{
    return static_cast<float>(static_cast<double>(tonnage) * FrameShare + armorTonnage + engineTonnage);
}

MCRefitRules::MCFit MCRefitRules::WhyNotFit(const MCMasterComponent& component, float tonnage, const MCRefitMech& mech,
                                            bool banned)
{
    if (mech.FreeTons < tonnage)
    {
        return MCFit::TooHeavy;
    }

    if (banned)
    {
        return MCFit::Banned;
    }

    // One ECM, sensor or probe per mech.
    if (IsEquipment(component.Form) && (mech.Forms & FormBit(component.Form)) != 0)
    {
        return MCFit::OneFitted;
    }

    const bool restricted = std::ranges::contains(RestrictedComps, component.MasterID);
    return !restricted || std::ranges::contains(RestrictedMechs, mech.NameIndex) ? MCFit::None : MCFit::NotThisMech;
}

void MCRefitRules::EmptySlots(MCItemSlots& slots)
{
    for (auto& location : slots)
    {
        location.fill({.Row = EmptySlot, .Column = 0, .MasterID = EmptySlot});
    }
}

std::optional<int32_t> MCRefitRules::PlaceItem(MCItemSlots& slots, MCComponents components, uint8_t masterID,
                                               int32_t itemNum, int32_t hits)
{
    const auto number = static_cast<uint8_t>(itemNum);
    const auto damage = static_cast<uint8_t>(hits);
    const auto slotsOf = [&](int32_t location)
    {
        return std::span(slots[static_cast<size_t>(location)])
            .first(static_cast<size_t>(NumLocationCriticalSpaces[static_cast<size_t>(location)]));
    };

    const auto fill = [&](int32_t location, bool setMaster) -> std::optional<int32_t>
    {
        for (MCItemSlot& entry : slotsOf(location))
        {
            if (entry.Row == EmptySlot)
            {
                entry.Row = number;
                entry.Column = damage;

                if (setMaster)
                {
                    entry.MasterID = masterID;
                }

                return location;
            }
        }

        return std::nullopt;
    };

    const auto holds = [&](int32_t location)
    {
        return std::ranges::any_of(slotsOf(location),
                                   [&](const MCItemSlot& slot) { return slot.MasterID == masterID; });
    };

    // OB-182 (fixed): MCX.EXE placed master ids below 100 by form, where a weapon matches no case, so Desperate
    // Measures' Rail Gun (98) and Light Gauss Rifle (99) got no critical slot in the profile a mission loads. They
    // still fired, but were never lost with a location, their fire arc followed the hull instead of the torso, and
    // each shot read its hot spot from body location 0xff, past the mech's body locations.
    if (masterID < FirstWeaponID)
    {
        switch (components[masterID].Form)
        {
            case MCComponentForm::Cockpit:
            case MCComponentForm::Sensor:
            case MCComponentForm::LifeSupport:
            case MCComponentForm::Ecm:
            case MCComponentForm::Probe:
            {
                // Head equipment (the component is not recorded).
                return fill(MechHead, false);
            }
            case MCComponentForm::Actuator:
            {
                if (masterID != 4 && masterID != 0x21)
                {
                    // Leg actuators: the left leg, or the right leg when the left already has one.
                    return fill(holds(MechLeftLeg) ? MechRightLeg : MechLeftLeg, true);
                }

                // Arm actuators (4 and 0x21): the left arm, or the right arm when the left already has one.
                return fill(holds(MechLeftArm) ? MechRightArm : MechLeftArm, true);
            }
            case MCComponentForm::Engine:
            case MCComponentForm::Gyroscope:
            {
                // Centre torso (the component is not recorded).
                return fill(MechCenterTorso, false);
            }
            case MCComponentForm::JumpJet:
            {
                // Jump jets: the leg with fewer of them, the left on a tie.
                // OB-092 (fixed): MCX.EXE read both legs at one slot index that only moved on when the left leg's slot
                // held a jet (and took master ids 10..13 as the jets), then put this jet in every empty slot of the
                // chosen leg.
                const auto countJets = [&](int32_t location)
                {
                    return std::ranges::count_if(
                        slotsOf(location), [components](const MCItemSlot& slot)
                        { return SlotForm(components, slot.MasterID) == MCComponentForm::JumpJet; });
                };

                return fill(countJets(MechRightLeg) < countJets(MechLeftLeg) ? MechRightLeg : MechLeftLeg, true);
            }
            default:
            {
                return std::nullopt;
            }
        }
    }

    // Weapons: the arm or side torso with room and the fewest weapons of their size, ties going to the one searched
    // first. Small weapons search the arms first, large weapons the side torsos.
    // OB-092 (fixed): MCX.EXE started the large search from the left torso's count but with the left arm chosen, so
    // large weapons piled into the left arm, and it wrote into a full location's slot 12 (the next location's first).
    static constexpr int32_t smallWeaponOrder[4] = {MechLeftArm, MechRightArm, MechLeftTorso, MechRightTorso};
    static constexpr int32_t largeWeaponOrder[4] = {MechLeftTorso, MechRightTorso, MechLeftArm, MechRightArm};
    const bool large = IsLargeWeapon(masterID);
    int32_t location = -1;
    int32_t fewest = 0;

    for (const int32_t candidate : large ? largeWeaponOrder : smallWeaponOrder)
    {
        if (std::ranges::none_of(slotsOf(candidate), [](const MCItemSlot& slot) { return slot.Row == EmptySlot; }))
        {
            continue;
        }

        const int32_t count = large ? LargeWeapons(slots[static_cast<size_t>(candidate)])
                                    : SmallWeapons(slots[static_cast<size_t>(candidate)], components);

        if (location < 0 || count < fewest)
        {
            location = candidate;
            fewest = count;
        }
    }

    // No arm or side torso has room: the weapon gets no critical slot.
    return location >= 0 ? fill(location, true) : std::nullopt;
}

bool MCRefitRules::IsLargeWeapon(uint8_t masterID)
{
    if ((masterID >= 100 && masterID <= 0x68) || (masterID >= 0x6e && masterID <= 0x71))
    {
        return true;
    }

    switch (masterID)
    {
        case 0x79:
        case 0x7a:
        case 0x83:
        case 0x84:
        case 0x8d:
        case 0x8e:
        case 0x91:
        case 0x92:
        case 0x96:
        case 0x97:
        case 0x9a:
            return true;
        default:
            return false;
    }
}

int32_t MCRefitRules::LargeWeapons(std::span<const MCItemSlot> location)
{
    return static_cast<int32_t>(
        std::ranges::count_if(location, [](const MCItemSlot& slot) { return IsLargeWeapon(slot.MasterID); }));
}

int32_t MCRefitRules::SmallWeapons(std::span<const MCItemSlot> location, MCComponents components)
{
    // Ammunition counts as a small weapon.
    const auto smallWeapon = [components](const MCItemSlot& slot)
    {
        const MCComponentForm form = SlotForm(components, slot.MasterID);
        return (form == MCComponentForm::WeaponEnergy || form == MCComponentForm::WeaponBallistic ||
                form == MCComponentForm::WeaponMissile || form == MCComponentForm::Ammo) &&
               !IsLargeWeapon(slot.MasterID);
    };

    return static_cast<int32_t>(std::ranges::count_if(location, smallWeapon));
}
