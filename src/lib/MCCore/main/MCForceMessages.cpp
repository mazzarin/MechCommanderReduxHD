#include "stdafx.h"
#include "main/MCForceMessages.h"
#include "linkup/MCLinkupMessages.h"
#include "network/MCMultiPlayer.h"

namespace
{
#pragma pack(push, 1)
    /// <summary>
    /// A "deploy force" message (MCMPMessageType::DeployForce): a mech or vehicle placed in a drop slot, with its pilot and
    /// components. Sent as <c>numItems * 2 + 0xd</c> bytes. The struct name is the port's.
    /// </summary>
    struct MCDeployForceMessage : public MCFIGuaranteedMessageHeader // Fixed layout: deploy force message
    {
        /// <summary>
        /// Bit 0 a mech (else a vehicle), bit 1 the Clan side, bits 2-3 the mech's name variant, bits 4-5 the lance,
        /// bits 6-7 the slot.
        /// </summary>
        uint8_t Flags = 0;
        /// <summary>The part's name index (the variant is added from the flags for mechs).</summary>
        uint8_t NameIndex = 0;
        /// <summary>The pilot's name index (0xff for a vehicle).</summary>
        uint8_t PilotNameIndex = 0;
        /// <summary>Never read (MCX.EXE sent 0xff, the port 0).</summary>
        uint8_t Padding = 0;
        uint8_t NumItems = 0;
        // Then NumItems master ids as 16-bit values (low byte first).
    };

    static_assert(sizeof(MCDeployForceMessage) == 0xd);

    /// <summary>A "remove force" message (MCMPMessageType::RemoveForce): a drop slot emptied. 10 bytes; the name is the port's.</summary>
    struct MCRemoveForceMessage : public MCFIGuaranteedMessageHeader // Fixed layout: remove force message
    {
        uint8_t Slot = 0;
        uint8_t Lance = 0;
    };

    static_assert(sizeof(MCRemoveForceMessage) == 10);
#pragma pack(pop)

    constexpr uint8_t FlagMech = 1;
    constexpr uint8_t FlagClan = 2;

    /// <summary>
    /// Port-only (Redux HD): what marks a co-op seat's unit after a deploy message's items (MCDeployForce::SeatUnit), and
    /// the bytes it takes with the unit's number.
    /// </summary>
    constexpr uint8_t SeatUnitMark = 0xc5;
    constexpr size_t SeatUnitBytes = 1 + sizeof(uint32_t);

    /// <summary>
    /// Port-only (Redux HD): a co-op 'Mech's MechWarrior after a deploy message's items (MCDeployForce::Pilot): a mark,
    /// then its skills, original and starting skills (a byte each), skill points (32-bit floats) and wounds (a byte).
    /// </summary>
    constexpr uint8_t PilotMark = 0xa9;
    constexpr size_t PilotBytes =
        1 + 3 * MCLogWarrior::NumSkills + MCLogWarrior::NumSkills * sizeof(float) + sizeof(MCDeployPilot::Wounds);

    /// <summary>
    /// A vehicle's profile after a deploy message's items (MCDeployForce::VehicleProfile): a mark, its length (a byte),
    /// then its letters.
    /// </summary>
    constexpr uint8_t VehicleProfileMark = 0xb3;
    constexpr size_t VehicleProfileHeadBytes = 2;
    constexpr std::string_view VehicleProfilePrefix = "pv";
    constexpr size_t LongestVehicleProfile = 8;

    /// <summary>The vehicle's profile <paramref name="bytes"/> hold and nothing more; empty when they hold none.</summary>
    std::string_view UnpackVehicleProfile(std::span<const uint8_t> bytes)
    {
        if (bytes.size() < VehicleProfileHeadBytes || bytes[0] != VehicleProfileMark ||
            bytes.size() != VehicleProfileHeadBytes + bytes[1])
        {
            return {};
        }

        const std::span<const uint8_t> letters = bytes.subspan(VehicleProfileHeadBytes);
        const std::string_view name(reinterpret_cast<const char*>(letters.data()), letters.size());
        return IsVehicleProfileName(name) ? name : std::string_view();
    }

    /// <summary>Writes <paramref name="pilot"/> into <paramref name="bytes"/> (PilotBytes of them), its mark first.</summary>
    void PackPilot(const MCDeployPilot& pilot, std::span<uint8_t> bytes)
    {
        size_t at = 0;
        bytes[at++] = PilotMark;

        for (const auto* skills : {&pilot.Skills, &pilot.OriginalSkills, &pilot.StartingSkills})
        {
            for (const char skill : *skills)
            {
                bytes[at++] = static_cast<uint8_t>(skill);
            }
        }

        std::memcpy(&bytes[at], pilot.SkillPoints.data(), sizeof(pilot.SkillPoints));
        at += sizeof(pilot.SkillPoints);
        bytes[at] = pilot.Wounds;
    }

    /// <summary>
    /// The MechWarrior in <paramref name="bytes"/>, as PackPilot writes it (its mark first); none when its state is out of
    /// range: a skill below 0, skill points below 0 or not numbers, or wounds that would kill.
    /// </summary>
    std::optional<MCDeployPilot> UnpackPilot(std::span<const uint8_t> bytes)
    {
        MCDeployPilot pilot;
        size_t at = 1;

        for (auto* skills : {&pilot.Skills, &pilot.OriginalSkills, &pilot.StartingSkills})
        {
            for (char& skill : *skills)
            {
                skill = static_cast<char>(bytes[at++]);

                if (static_cast<int8_t>(skill) < 0)
                {
                    return std::nullopt;
                }
            }
        }

        std::memcpy(pilot.SkillPoints.data(), &bytes[at], sizeof(pilot.SkillPoints));
        at += sizeof(pilot.SkillPoints);
        pilot.Wounds = bytes[at];

        if (!std::ranges::all_of(pilot.SkillPoints,
                                 [](float points) { return std::isfinite(points) && points >= 0.0f; }) ||
            static_cast<float>(pilot.Wounds) >= MCLogWarrior::FullHealth)
        {
            return std::nullopt;
        }

        return pilot;
    }
}

auto IsVehicleProfileName(std::string_view name) -> bool
{
    return name.size() > VehicleProfilePrefix.size() && name.size() <= LongestVehicleProfile &&
           MCPort::StrICmp(name.substr(0, VehicleProfilePrefix.size()), VehicleProfilePrefix) == 0 &&
           std::ranges::all_of(name,
                               [](char letter)
                               {
                                   return (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'z') ||
                                          (letter >= 'A' && letter <= 'Z');
                               });
}

auto PackDeployForce(const MCDeployForce& force) -> std::vector<uint8_t>
{
    // The original's message size keeps the count's low byte.
    const size_t count = force.Items.size() & 0xff;
    const size_t itemsEnd = sizeof(MCDeployForceMessage) + count * 2;
    const size_t seatUnitEnd = itemsEnd + (force.SeatUnit.has_value() ? SeatUnitBytes : 0);
    std::vector<uint8_t> bytes(seatUnitEnd + (force.Pilot.has_value() ? PilotBytes : 0));
    MCDeployForceMessage message;
    message.Header = GuaranteedHeader(MCMPMessageType::DeployForce);
    message.Flags =
        static_cast<uint8_t>((force.IsMech ? FlagMech : 0) | (force.ClanSide ? FlagClan : 0) |
                             ((force.NameVariant & 3) << 2) | ((force.Lance & 3) << 4) | ((force.Slot & 3) << 6));
    message.NameIndex = force.NameIndex;
    message.PilotNameIndex = force.PilotNameIndex;
    message.NumItems = static_cast<uint8_t>(force.Items.size());
    std::memcpy(bytes.data(), &message, sizeof(message));

    for (size_t index = 0; index < count; index++)
    {
        bytes[sizeof(MCDeployForceMessage) + index * 2] = force.Items[index];
    }

    if (force.SeatUnit.has_value())
    {
        bytes[itemsEnd] = SeatUnitMark;
        std::memcpy(&bytes[itemsEnd + 1], &*force.SeatUnit, sizeof(uint32_t));
    }

    if (force.Pilot.has_value())
    {
        PackPilot(*force.Pilot, std::span(bytes).subspan(seatUnitEnd));
    }

    if (IsVehicleProfileName(force.VehicleProfile))
    {
        bytes.push_back(VehicleProfileMark);
        bytes.push_back(static_cast<uint8_t>(force.VehicleProfile.size()));
        bytes.insert(bytes.end(), force.VehicleProfile.begin(), force.VehicleProfile.end());
    }

    return bytes;
}

auto UnpackDeployForce(std::span<const uint8_t> message) -> std::optional<MCDeployForce>
{
    if (message.size() < sizeof(MCDeployForceMessage))
    {
        return std::nullopt;
    }

    MCDeployForceMessage header;
    std::memcpy(&header, message.data(), sizeof(header));
    MCDeployForce force;
    force.IsMech = (header.Flags & FlagMech) != 0;
    force.ClanSide = (header.Flags & FlagClan) != 0;
    force.NameVariant = static_cast<uint8_t>((header.Flags >> 2) & 3);
    force.Lance = static_cast<uint8_t>((header.Flags >> 4) & 3);
    force.Slot = static_cast<uint8_t>(header.Flags >> 6);
    force.NameIndex = header.NameIndex;
    force.PilotNameIndex = header.PilotNameIndex;

    if (message.size() < sizeof(MCDeployForceMessage) + header.NumItems * 2u)
    {
        return std::nullopt;
    }

    for (size_t index = 0; index < header.NumItems; index++)
    {
        force.Items.push_back(message[sizeof(MCDeployForceMessage) + index * 2]);
    }

    // Port-only (Redux HD): after the items, a co-op seat's unit, then a co-op 'Mech's MechWarrior, then a match's
    // vehicle's profile, each when it has one, and nothing after them; anything else there is read as none of them. A message whose MechWarrior is out of
    // range is none (issue #25: it comes from another machine).
    const std::span<const uint8_t> rest = message.subspan(sizeof(MCDeployForceMessage) + header.NumItems * 2u);
    const bool seatUnit = rest.size() >= SeatUnitBytes && rest[0] == SeatUnitMark;
    const std::span<const uint8_t> afterSeatUnit = rest.subspan(seatUnit ? SeatUnitBytes : 0);
    const bool pilot = afterSeatUnit.size() >= PilotBytes && afterSeatUnit[0] == PilotMark;

    const std::span<const uint8_t> afterPilot = afterSeatUnit.subspan(pilot ? PilotBytes : 0);
    force.VehicleProfile = UnpackVehicleProfile(afterPilot);

    if (!afterPilot.empty() && force.VehicleProfile.empty())
    {
        return force;
    }

    if (seatUnit)
    {
        uint32_t number = 0;
        std::memcpy(&number, &rest[1], sizeof(number));
        force.SeatUnit = number;
    }

    if (pilot)
    {
        force.Pilot = UnpackPilot(afterSeatUnit);

        if (!force.Pilot.has_value())
        {
            return std::nullopt;
        }
    }

    return force;
}

auto PackRemoveForce(uint8_t lance, uint8_t slot) -> std::vector<uint8_t>
{
    MCRemoveForceMessage message;
    message.Header = GuaranteedHeader(MCMPMessageType::RemoveForce);
    message.Lance = lance;
    message.Slot = slot;
    std::vector<uint8_t> bytes(sizeof(message));
    std::memcpy(bytes.data(), &message, sizeof(message));
    return bytes;
}

auto UnpackRemoveForce(std::span<const uint8_t> message) -> std::optional<int32_t>
{
    if (message.size() < sizeof(MCRemoveForceMessage))
    {
        return std::nullopt;
    }

    MCRemoveForceMessage remove;
    std::memcpy(&remove, message.data(), sizeof(remove));
    return remove.Slot + remove.Lance * 4;
}
