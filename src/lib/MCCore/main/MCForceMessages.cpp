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
    /// the bytes it takes with the unit's place.
    /// </summary>
    constexpr uint8_t SeatUnitMark = 0xc5;
    constexpr size_t SeatUnitBytes = 2;
}

auto PackDeployForce(const MCDeployForce& force) -> std::vector<uint8_t>
{
    // The original's message size keeps the count's low byte.
    const size_t count = force.Items.size() & 0xff;
    const size_t itemsEnd = sizeof(MCDeployForceMessage) + count * 2;
    std::vector<uint8_t> bytes(itemsEnd + (force.SeatUnit.has_value() ? SeatUnitBytes : 0));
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
        bytes[itemsEnd + 1] = *force.SeatUnit;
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

    // Port-only (Redux HD): a co-op seat's unit after the items.
    const std::span<const uint8_t> rest = message.subspan(sizeof(MCDeployForceMessage) + header.NumItems * 2u);

    if (rest.size() == SeatUnitBytes && rest[0] == SeatUnitMark)
    {
        force.SeatUnit = rest[1];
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
