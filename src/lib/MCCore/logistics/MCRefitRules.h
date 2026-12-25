#pragma once

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): the refit's rules, the original's (logistics\logrep.cpp),
// with no game round them: what a part weighs with its ammunition, what keeps one off a 'Mech, and which critical slot
// each of a 'Mech's items goes to. The 'MECH BAY (logistics/MCMechBay.h) and the profiles a save or a mission's start
// writes (MCLogMech::PlaceItem) call them, and so does the map editor for a unit with equipment of its own
// (mission/MCUnitEquipment.h): one set of rules. Only the standard library: the map editor builds it (MCEditor.vcxproj),
// and mc_tests tests it on every platform.

#include "object/MCMasterComponent.h"
#include "object/MCMechLocations.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace MCRefitRules
{
    /// <summary>The master component table, by id: a row for every id a byte can hold.</summary>
    using MCComponents = std::span<const MCMasterComponent>;

    /// <summary>The master components a mech can only mount when its name index is one of <see cref="RestrictedMechs"/>.</summary>
    inline constexpr std::array<uint8_t, 5> RestrictedComps = {15, 37, 38, 42, 43};
    inline constexpr std::array<int32_t, 3> RestrictedMechs = {5, 0xe, 0x10};
    /// <summary>Those mechs, as a sentence names them.</summary>
    inline constexpr std::string_view RestrictedMechNames = "a Cougar, a Raven or an Uller";

    /// <summary>What keeps a part off a mech.</summary>
    enum class MCFit : uint8_t
    {
        /// <summary>It fits.</summary>
        None,
        /// <summary>No mech is picked.</summary>
        NoMech,
        /// <summary>More tons than the mech has free (the original's message 99).</summary>
        TooHeavy,
        /// <summary>One ECM, sensor or probe a mech, and it has one.</summary>
        OneFitted,
        /// <summary>A match's weapon bans ban it.</summary>
        Banned,
        /// <summary>Only a few mechs take it.</summary>
        NotThisMech
    };

    /// <summary>An energy, ballistic or missile weapon.</summary>
    bool IsWeapon(MCComponentForm form);
    /// <summary>A sensor, ECM or probe.</summary>
    bool IsEquipment(MCComponentForm form);
    /// <summary>A weapon with its own ammunition (ballistic and missile): moving it moves an ammunition item too.</summary>
    bool UsesAmmo(MCComponentForm form);
    /// <summary>
    /// Whether a mech's payload weight counts a component of <paramref name="form"/>: a weapon, ammunition or a sensor,
    /// ECM, probe or jammer.
    /// </summary>
    bool InPayload(MCComponentForm form);

    /// <summary>What component <paramref name="masterID"/> weighs, a weapon with its ammunition.</summary>
    float FittedTons(MCComponents components, uint8_t masterID);

    /// <summary>
    /// The tons a unit's frame takes before its items: the mech's own weight in <paramref name="tonnage"/> tons, with its
    /// armour and engine.
    /// </summary>
    float FrameTons(float tonnage, float armorTonnage, float engineTonnage);

    /// <summary>A mech as a part goes on it.</summary>
    struct MCRefitMech
    {
        double FreeTons = 0.0;
        int32_t NameIndex = 0;
        /// <summary>The kinds of parts it has, a bit each (<see cref="FormBit"/>).</summary>
        uint32_t Forms = 0;
    };

    constexpr uint32_t FormBit(MCComponentForm form)
    {
        return 1u << static_cast<uint32_t>(form);
    }

    /// <summary>
    /// What keeps <paramref name="component"/>, which weighs <paramref name="tonnage"/> with its ammunition, off
    /// <paramref name="mech"/>; <paramref name="banned"/>, a match's weapon bans ban it.
    /// </summary>
    MCFit WhyNotFit(const MCMasterComponent& component, float tonnage, const MCRefitMech& mech, bool banned = false);

    /// <summary>The most critical slots a body location has (<c>NumLocationCriticalSpaces</c>).</summary>
    inline constexpr size_t MaxCriticalSlots = 12;
    /// <summary>The critical slot of an empty <see cref="MCItemSlot"/>.</summary>
    inline constexpr uint8_t EmptySlot = 0xff;
    /// <summary>
    /// The first weapon's master id: <see cref="PlaceItem"/> places the components below it by form. Desperate
    /// Measures' Rail Gun (98) and Light Gauss Rifle (99) come before the original game's first weapon (100).
    /// </summary>
    inline constexpr uint8_t FirstWeaponID = 98;

    /// <summary>
    /// A critical slot's occupant, as a profile's <c>Component:n</c> pair: <see cref="Row"/> is the copy's item number
    /// (0xff = empty), <see cref="Column"/> its damage, then the component.
    /// </summary>
    struct MCItemSlot
    {
        uint8_t Row = 0;
        uint8_t Column = 0;
        uint8_t MasterID = 0;
    };

    /// <summary>The critical slots of a mech's eight body locations.</summary>
    using MCItemSlots = std::array<std::array<MCItemSlot, MaxCriticalSlots>, NumMechBodyLocations>;

    /// <summary>Empties every slot of <paramref name="slots"/>, to place a mech's items in them anew.</summary>
    void EmptySlots(MCItemSlots& slots);

    /// <summary>
    /// Puts copy <paramref name="itemNum"/> (damage <paramref name="hits"/>) of component <paramref name="masterID"/>
    /// in the first free critical slot of the location its form goes to.
    /// </summary>
    /// <returns>The location; none when it takes no slot, or there is no room.</returns>
    std::optional<int32_t> PlaceItem(MCItemSlots& slots, MCComponents components, uint8_t masterID, int32_t itemNum,
                                     int32_t hits);

    /// <summary>Whether weapon <paramref name="masterID"/> takes a large slot.</summary>
    bool IsLargeWeapon(uint8_t masterID);
    /// <summary>The large weapons in <paramref name="location"/>'s slots.</summary>
    int32_t LargeWeapons(std::span<const MCItemSlot> location);
    /// <summary>The small weapons (and ammunition) in <paramref name="location"/>'s slots.</summary>
    int32_t SmallWeapons(std::span<const MCItemSlot> location, MCComponents components);
}
