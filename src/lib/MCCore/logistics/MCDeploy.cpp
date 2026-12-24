#include "stdafx.h"
#include "logistics/MCDeploy.h"
#include "logistics/MCChatView.h"
#include "logistics/MCPlanningActions.h"
#include "linkup/MCFidpPlayer.h"
#include "linkup/MCSessionManager.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGameStrings.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "mission/MCCoopIds.h"
#include "mission/MCMission.h"
#include "network/MCMultiPlayer.h"
#include "object/MCMasterComponent.h"
#include "platform/MCInput.h"
#include "sprite/MCHdArt.h"
#include "ui/MCRmlLayer.h"

int32_t CurDeployTonnage = 0;
int32_t MaxDeployTonnage = 0;

namespace
{
    /// <summary>The keys held with the right button to send a unit to group 1, 2 or 3, and the held bit of their state.</summary>
    constexpr std::array<int32_t, MCDeploy::Groups> GroupKeys = {'1', '2', '3'};
    constexpr int32_t KeyHeld = 0x8000;
    /// <summary>The same keys as SDL names them, for the remade menus, which take them from the game (MCRmlLayer::Held).</summary>
    constexpr std::array<SDL_Keycode, MCDeploy::Groups> GroupKeycodes = {SDLK_1, SDLK_2, SDLK_3};
    /// <summary>The original's strings: a unit too heavy, a damaged engine, a destroyed location, the units' limit.</summary>
    constexpr uint32_t TooHeavyString = 0x4c;
    constexpr uint32_t EngineDamagedString = 0x35d;
    constexpr uint32_t LocationDestroyedString = 0x364;
    constexpr uint32_t TooManyUnitsString = 0x373;
    /// <summary>A match's "ready" chat line (string 0x379, the player's name in it) and the original's buffer for it.</summary>
    constexpr uint32_t ReadyString = 0x379;
    constexpr uint32_t ReadyStringLength = 199;
    constexpr size_t ReadyChatMost = 303;
    /// <summary>The strings' buffer the original read them into.</summary>
    constexpr uint32_t StringLength = 0xfe;

    uint64_t TheRevision = 0;
    bool TheLock = false;
    /// <summary>Port-only (Redux HD): a ready co-op guest asked the host to pick again, its answer awaited.</summary>
    bool TheUnreadyAsked = false;
    /// <summary>
    /// Port-only (Redux HD): a co-op guest pressed BEGIN MISSION with orders the host hasn't answered: held as a ready
    /// player, and said to be one once they are (MCDeploy::ReadyOnceAnswered).
    /// </summary>
    bool TheReadyWaits = false;
    /// <summary>
    /// Port-only (Redux HD): a co-op player's drop being put back (MCDeploy::PutBackKept): its steps aren't told to the
    /// other players, only where it ends.
    /// </summary>
    bool TheQuiet = false;

    std::optional<MCDeploy::MCKeptDrop> TheKeptDrop;

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Planning orders"): a co-op seat's unit's number in its key, so
    /// of two alike the same goes back; nothing where nothing is numbered.
    /// </summary>
    std::string SeatNumberKey(const MCLogPart& part)
    {
        return part.SeatNumber != 0 ? std::format("|#{}", part.SeatNumber) : std::string();
    }

    std::string MechKey(const MCLogistics& logistics, const MCLogMech& mech)
    {
        std::shared_ptr<MCLogWarrior> pilot;
        logistics.AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, pilot);
        return (pilot != nullptr ? std::format("{}|{}|{}", mech.FileName, pilot->Callsign, pilot->Name)
                                 : mech.FileName) +
               SeatNumberKey(mech);
    }

    std::string VehicleKey(const MCLogVehicle& vehicle)
    {
        std::string key = vehicle.FileName + SeatNumberKey(vehicle);

        for (size_t at = 0; at < MCLogVehicle::NumLocations; at++)
        {
            key += std::format("|{},{}", vehicle.CurArmorPoints[at], vehicle.CurInternalStructure[at]);
        }

        return key;
    }

    /// <summary>The first of <paramref name="parts"/> not in the drop whose key (<paramref name="keyOf"/>) is <paramref name="key"/>.</summary>
    template <typename Part, typename KeyOf>
    std::shared_ptr<Part> Waiting(const std::vector<std::shared_ptr<Part>>& parts, const std::string& key, KeyOf keyOf)
    {
        const auto found = std::ranges::find_if(parts, [&](const std::shared_ptr<Part>& part)
                                                { return !part->Deployed && keyOf(*part) == key; });
        return found != parts.end() ? *found : nullptr;
    }

    MCLogistics& Logistics()
    {
        return *GlobalLog();
    }

    MCLogistics::DeploySlot& DeploySlotOf(size_t slot)
    {
        return Logistics().DeploySlots[slot / MCDeploy::GroupSlots][slot % MCDeploy::GroupSlots];
    }

    /// <summary>
    /// Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): tells a co-op room's other players this
    /// player's drop, its tons and units, when it changed (MCMultiPlayer::SendCoopDrop).
    /// </summary>
    void TellCoopDrop()
    {
        if (TheQuiet || MultiPlayer() == nullptr || !MCCoopIds::Played())
        {
            return;
        }

        // This player's own slots (a match's SlotUnit shows its teammates' units too).
        int32_t units = 0;

        for (size_t slot = 0; slot < MCDeploy::Slots; slot++)
        {
            const MCLogistics::DeploySlot& deploy = DeploySlotOf(slot);
            units += deploy.Unit >= 0 || deploy.Vehicle >= 0 ? 1 : 0;
        }

        MultiPlayer()->SendCoopDrop(CurDeployTonnage, units, MCDeploy::Locked() && !TheReadyWaits);
    }

    /// <summary>This player said ready to the match's others, with 1998's line in the chat.</summary>
    void SayReady()
    {
        // Port-only (Redux HD): a co-op player's drop, ready, goes before its ready message, so the host weighs the team's
        // drop with its tons when it is the last to be ready (HandleAppReadyForBattle).
        TellCoopDrop();
        MultiPlayer()->SendReadyForBattle();
        // Port-only (the WIP 15 review): the name in the chat's 1998 bytes, as a said line's sender's (MCChatView).
        std::string text =
            MCFormatPrintf(LoadGameString(ReadyString, ReadyStringLength).c_str(),
                           MCChatView::AsNameBytes(MultiPlayer()->SessionManager->MyPlayer()->Name).c_str());
        // The original's 304-byte buffer.
        text.resize(std::min(text.size(), ReadyChatMost));
        // Port-only (Redux HD): marked the game's notice, so the room's chat shows it as the game's (MCChatKind).
        MultiPlayer()->SendChat(0, text.data(), MCChatKind::Notice);
    }

    /// <summary>
    /// Port-only (Redux HD): a ready co-op player no longer ready: the drop unlocked for the player to pick again, the
    /// host's check-in of it cleared (here, or by the drop it tells) and its light the team's again.
    /// </summary>
    void Unready()
    {
        MCDeploy::SetLocked(false);
        MCMultiPlayer& game = *MultiPlayer();
        const uint32_t me = game.SessionManager->MyPlayer()->Id;
        game.ClearCheckIn(me);

        if (Logistics().PlayerLights != nullptr)
        {
            Logistics().PlayerLights->SetPlayerStatus(me, MCDeploy::OnTeamLight);
        }

        TellCoopDrop();
    }

    /// <summary>The drop's tons with <paramref name="part"/>'s added (or, with <paramref name="sign"/> -1, taken off).</summary>
    int32_t TonsWith(const MCLogPart& part, float sign)
    {
        return static_cast<int32_t>(static_cast<float>(CurDeployTonnage) + sign * part.CurTonnage);
    }

    /// <summary>
    /// Adds up the tons of the units in <paramref name="group"/>'s slots (the original's running <c>__ftol</c> of an int
    /// plus the float tons).
    /// </summary>
    int32_t SlotsTons(size_t group)
    {
        int32_t tons = 0;

        for (const MCLogistics::DeploySlot& slot : Logistics().DeploySlots[group])
        {
            if (slot.Unit >= 0)
            {
                std::shared_ptr<MCLogMech> mech;
                Logistics().ForceMechList->GetMechInfo(slot.Unit, mech);
                tons = static_cast<int32_t>(static_cast<float>(tons) + mech->CurTonnage);
            }
            else if (slot.Vehicle >= 0)
            {
                std::shared_ptr<MCLogVehicle> vehicle;
                Logistics().ForceVehicleList->GetVehicleInfo(slot.Vehicle, vehicle);
                tons = static_cast<int32_t>(static_cast<float>(tons) + vehicle->CurTonnage);
            }
        }

        return tons;
    }

    /// <summary>The mech <paramref name="part"/> is, or null for a vehicle (the original's PartType 1).</summary>
    std::shared_ptr<MCLogMech> AsMech(MCLogPart& part)
    {
        return part.PartType == 1 ? std::static_pointer_cast<MCLogMech>(part.shared_from_this()) : nullptr;
    }

    std::shared_ptr<MCLogVehicle> AsVehicle(MCLogPart& part)
    {
        return part.PartType == 1 ? nullptr : std::static_pointer_cast<MCLogVehicle>(part.shared_from_this());
    }

    /// <summary>
    /// The player's unit in slot <paramref name="slot"/> (which holds one) out of the drop: the slot empty, the unit
    /// and a 'Mech's pilot out of it, the 'Mech's HD art let go, the drop's tons counted again from its slots, the
    /// other players told. Every way out of the drop but a swap's (MCDeploy::TakeOut, MCDeploy::LeaveDrop).
    /// </summary>
    void Empty(size_t slot)
    {
        MCLogistics& logistics = Logistics();
        MCLogistics::DeploySlot& deploy = DeploySlotOf(slot);
        TheRevision++;

        if (deploy.Unit < 0)
        {
            std::shared_ptr<MCLogVehicle> vehicle;
            logistics.ForceVehicleList->GetVehicleInfo(deploy.Vehicle, vehicle);
            vehicle->Deployed = false;
            deploy.Vehicle = -1;
        }
        else
        {
            std::shared_ptr<MCLogMech> mech;
            logistics.ForceMechList->GetMechInfo(deploy.Unit, mech);
            mech->Deployed = false;
            deploy.Unit = -1;
            logistics.AssignedWarriorList->SetDeployed(mech->PilotIndex, false);
            // Port-only (SPEC-memory.md's "The GPU from the briefing"): the mission's no more until it's put in a slot again.
            MCHdArt::MechTakenOff(mech->HdFolders);
        }

        MCDeploy::CountTons();
        logistics.SendRemoveForceMessage(static_cast<int>(slot / MCDeploy::GroupSlots),
                                         static_cast<int>(slot % MCDeploy::GroupSlots));
    }

    /// <summary>
    /// The original's PlaceInEmptySlot: <paramref name="part"/> into the empty slot <paramref name="slot"/> when it fits
    /// (or the limit is lifted); false when it doesn't.
    /// </summary>
    bool PlaceInEmpty(MCLogPart& part, size_t slot)
    {
        MCLogistics& logistics = Logistics();
        MCLogistics::DeploySlot& deploy = DeploySlotOf(slot);
        const auto group = static_cast<int32_t>(slot / MCDeploy::GroupSlots);
        const auto place = static_cast<int32_t>(slot % MCDeploy::GroupSlots);

        if (!MCDeploy::Fits(part) && MCDeploy::LimitHolds())
        {
            return false;
        }

        if (const std::shared_ptr<MCLogMech> mech = AsMech(part); mech != nullptr)
        {
            logistics.SendAddMechMessage(*mech, group, place);
            deploy.Unit = logistics.ForceMechList->GetMechIndex(mech);
            CurDeployTonnage = TonsWith(*mech, 1.0f);
            mech->Deployed = true;
            logistics.AssignedWarriorList->SetDeployed(mech->PilotIndex, true);
            // Port-only (SPEC-memory.md's "From the briefing"): its HD art read from now, behind the briefing.
            MCHdArt::HoldMechAhead(mech->HdFolders);
            return true;
        }

        const std::shared_ptr<MCLogVehicle> vehicle = AsVehicle(part);
        logistics.SendAddVehicleMessage(*vehicle, group, place);
        deploy.Vehicle = logistics.ForceVehicleList->GetVehicleIndex(vehicle);
        CurDeployTonnage = TonsWith(*vehicle, 1.0f);
        vehicle->Deployed = true;
        return true;
    }

    /// <summary>
    /// The original's drop onto a filled slot: the unit there leaves the drop, then <paramref name="part"/> goes in when
    /// it fits what is free (the limit's lifting not asked, as the original's); false when it doesn't.
    /// </summary>
    bool PlaceOverOccupant(MCLogPart& part, size_t slot)
    {
        MCLogistics& logistics = Logistics();
        MCLogistics::DeploySlot& deploy = DeploySlotOf(slot);
        const auto group = static_cast<int32_t>(slot / MCDeploy::GroupSlots);
        const auto place = static_cast<int32_t>(slot % MCDeploy::GroupSlots);
        const std::shared_ptr<MCLogMech> mech = AsMech(part);
        const std::shared_ptr<MCLogVehicle> vehicle = AsVehicle(part);
        // The occupant's kind sets one difference: a mech put in a mech's place has its pilot left unmarked (OB-166).
        const bool mechWasThere = deploy.Unit > -1;

        if (mechWasThere)
        {
            // A mech was there: it leaves the force's drop. (Original behaviour (OB-166): its pilot stays marked
            // deployed, and a mech put in its place isn't marked.)
            std::shared_ptr<MCLogMech> occupant;
            logistics.ForceMechList->GetMechInfo(deploy.Unit, occupant);
            CurDeployTonnage = TonsWith(*occupant, -1.0f);
            occupant->Deployed = false;
            deploy.Unit = -1;
            // Port-only (SPEC-memory.md's "The GPU from the briefing"): the mission's no more.
            MCHdArt::MechTakenOff(occupant->HdFolders);
        }
        else
        {
            std::shared_ptr<MCLogVehicle> occupant;
            logistics.ForceVehicleList->GetVehicleInfo(deploy.Vehicle, occupant);
            CurDeployTonnage = TonsWith(*occupant, -1.0f);
            occupant->Deployed = false;
            deploy.Vehicle = -1;
        }

        // OB-199 (fixed): the one there is out of the drop whatever comes next, and the other players are told so as it
        // goes. Refused as too heavy, the original told them nothing: their games kept it in the slot and wrote it into
        // the match's mission, which each game writes from its own slots, so the games started with different forces.
        logistics.SendRemoveForceMessage(group, place);

        if (!MCDeploy::Fits(part))
        {
            return false;
        }

        if (mech != nullptr)
        {
            logistics.SendAddMechMessage(*mech, group, place);
            deploy.Vehicle = -1;
            deploy.Unit = logistics.ForceMechList->GetMechIndex(mech);
            CurDeployTonnage = TonsWith(*mech, 1.0f);
            mech->Deployed = true;

            if (!mechWasThere)
            {
                logistics.AssignedWarriorList->SetDeployed(mech->PilotIndex, true);
            }

            // Port-only (SPEC-memory.md's "From the briefing"): as PlaceInEmpty's.
            MCHdArt::HoldMechAhead(mech->HdFolders);
            return true;
        }

        logistics.SendAddVehicleMessage(*vehicle, group, place);
        deploy.Unit = -1;
        deploy.Vehicle = logistics.ForceVehicleList->GetVehicleIndex(vehicle);
        CurDeployTonnage = TonsWith(*vehicle, 1.0f);
        vehicle->Deployed = true;
        return true;
    }
}

namespace
{
    /// <summary><paramref name="part"/> and its pilot marked in the drop, or out of it.</summary>
    void MarkInDrop(MCLogPart& part, bool inDrop)
    {
        TheRevision++;
        part.Deployed = inDrop;

        if (const std::shared_ptr<MCLogMech> mech = AsMech(part); mech != nullptr)
        {
            Logistics().AssignedWarriorList->SetDeployed(mech->PilotIndex, inDrop);
        }
    }

    /// <summary>
    /// <paramref name="each"/> told of the units READY AREA lists, in its order: the force's mechs with a pilot not in
    /// the drop, then its vehicles not in it, <paramref name="carried"/> among them.
    /// </summary>
    template <typename Each> void ForEachReady(Each each, MCOptionalRef<const MCLogPart> carried = std::nullopt)
    {
        const MCLogistics& logistics = Logistics();
        const auto waits = [carried](const MCLogPart& unit)
        { return unit.Deployed == 0 || (carried.has_value() && &carried->get() == &unit); };

        for (const std::shared_ptr<MCLogMech>& mech : logistics.ForceMechList->Mechs)
        {
            if (mech->PilotIndex >= 0 && waits(*mech))
            {
                each(mech);
            }
        }

        for (const std::shared_ptr<MCLogVehicle>& vehicle : logistics.ForceVehicleList->Vehicles)
        {
            if (waits(*vehicle))
            {
                each(vehicle);
            }
        }
    }
}

auto MCDeploy::ReadyUnits(MCOptionalRef<const MCLogPart> carried) -> std::vector<std::shared_ptr<MCLogPart>>
{
    std::vector<std::shared_ptr<MCLogPart>> units;
    ForEachReady([&units](const auto& unit) { units.push_back(unit); }, carried);
    return units;
}

auto MCDeploy::ReadyCount() -> size_t
{
    size_t count = 0;
    ForEachReady([&count](const auto& /*unit*/) { ++count; });
    return count;
}

auto MCDeploy::SlotUnit(size_t slot) -> std::shared_ptr<MCLogPart>
{
    const MCLogistics& logistics = Logistics();
    const MCLogistics::DeploySlot& deploy = logistics.DeploySlots[slot / GroupSlots][slot % GroupSlots];

    if (deploy.Unit >= 0)
    {
        std::shared_ptr<MCLogMech> mech;
        logistics.ForceMechList->GetMechInfo(deploy.Unit, mech);
        return mech;
    }

    if (deploy.Vehicle >= 0)
    {
        std::shared_ptr<MCLogVehicle> vehicle;
        logistics.ForceVehicleList->GetVehicleInfo(deploy.Vehicle, vehicle);
        return vehicle;
    }

    if (MultiPlayer() != nullptr)
    {
        return logistics.DropSlots[slot / GroupSlots][slot % GroupSlots].Part.lock();
    }

    return nullptr;
}

auto MCDeploy::Open(size_t slot) -> bool
{
    return slot < Slots && Logistics().LocalDropSlot[slot];
}

auto MCDeploy::GroupShown(size_t group) -> bool
{
    const std::array<bool, MCLogistics::NumDropSlots>& open = Logistics().LocalDropSlot;
    const bool match = MultiPlayer() != nullptr;
    return group == 0 || (group == 1 && (match || open[GroupSlots])) ||
           (group == 2 && (match || (open[GroupSlots] && open[2 * GroupSlots])));
}

auto MCDeploy::SlotOf(const MCLogPart& part) -> std::optional<size_t>
{
    for (size_t slot = 0; slot < Slots; slot++)
    {
        const MCLogistics::DeploySlot& deploy = DeploySlotOf(slot);

        if (deploy.Unit < 0 && deploy.Vehicle < 0)
        {
            continue;
        }

        if (const std::shared_ptr<MCLogPart> unit = SlotUnit(slot); unit.get() == &part)
        {
            return slot;
        }
    }

    return std::nullopt;
}

auto MCDeploy::GroupTons(size_t group) -> int32_t
{
    if (MultiPlayer() == nullptr)
    {
        return SlotsTons(group);
    }

    // Multiplayer: a group counts once one of its slots holds a unit (the second always with two players).
    bool occupied = group == 1 && MultiPlayer()->HomeTeamShares() == 2;

    for (size_t slot = 0; slot < GroupSlots && !occupied; slot++)
    {
        const MCLogistics::DeploySlot& deploy = Logistics().DeploySlots[group][slot];

        if (deploy.Unit >= 0)
        {
            std::shared_ptr<MCLogMech> mech;
            Logistics().ForceMechList->GetMechInfo(deploy.Unit, mech);
            occupied = mech != nullptr;
        }
        else if (deploy.Vehicle >= 0)
        {
            // Original behaviour (OB-082): the vehicle looked up is the first group's, whatever the group.
            std::shared_ptr<MCLogVehicle> vehicle;
            Logistics().ForceVehicleList->GetVehicleInfo(Logistics().DeploySlots[0][slot].Vehicle, vehicle);
            occupied = vehicle != nullptr;
        }
    }

    return occupied ? SlotsTons(group) : 0;
}

auto MCDeploy::ShownGroupTons(size_t group) -> int32_t
{
    if (MultiPlayer() == nullptr || !MCCoopIds::Played())
    {
        return GroupTons(group);
    }

    int32_t tons = 0;

    for (size_t slot = group * GroupSlots; slot < (group + 1) * GroupSlots; slot++)
    {
        if (const std::shared_ptr<MCLogPart> part = SlotUnit(slot); part != nullptr)
        {
            tons = static_cast<int32_t>(static_cast<float>(tons) + part->CurTonnage);
        }
    }

    return tons;
}

auto MCDeploy::CountTons() -> void
{
    TheRevision++;

    if (MultiPlayer() != nullptr)
    {
        // A group counts once one of its slots holds a unit (GroupTons).
        CurDeployTonnage = 0;

        for (size_t group = 0; group < Groups; group++)
        {
            CurDeployTonnage += GroupTons(group);
        }

        TellCoopDrop();
        return;
    }

    CurDeployTonnage = GroupTons(0);

    if (Logistics().LocalDropSlot[GroupSlots])
    {
        CurDeployTonnage += GroupTons(1);

        if (Logistics().LocalDropSlot[2 * GroupSlots])
        {
            CurDeployTonnage += GroupTons(2);
        }
    }
}

auto MCDeploy::TeamTons() -> int32_t
{
    if (MultiPlayer() == nullptr || !MCCoopIds::Played())
    {
        return CurDeployTonnage;
    }

    return CurDeployTonnage + MultiPlayer()->CoopOthersTons();
}

auto MCDeploy::TeamChanged() -> void
{
    TheRevision++;

    if (!Locked() || DropFits())
    {
        return;
    }

    // Every game sees the same tons, so each ready one over the pool unlocks itself; its player picks again, and the
    // host's check-in of it is cleared (here, or by the drop it tells).
    SDL_Log("Co-op drop: the team's %d tons are over the mission's %d; this player picks again", TeamTons(),
            MaxDeployTonnage);
    Unready();
}

auto MCDeploy::DropFits() -> bool
{
    return TeamTons() <= MaxDeployTonnage || !LimitHolds();
}

auto MCDeploy::Fits(const MCLogPart& part) -> bool
{
    return !(static_cast<float>(MaxDeployTonnage) < static_cast<float>(TeamTons()) + part.CurTonnage);
}

auto MCDeploy::LimitHolds() -> bool
{
    return !Logistics().HammerDown;
}

auto MCDeploy::CantDrop(const MCLogPart& part) -> MCRefusal
{
    if (part.LocalPart == 0)
    {
        return MCRefusal::NotOwn;
    }

    if (part.PartType != 1)
    {
        return MCRefusal::None;
    }

    return DamageRefusal(static_cast<const MCLogMech&>(part));
}

auto MCDeploy::DamageRefusal(const MCLogMech& mech) -> MCRefusal
{
    const auto& items = mech.Inventory->Items;
    const auto engine =
        std::ranges::find_if(items, [](const std::shared_ptr<MCLogInventoryItem>& item)
                             { return MasterComponentList[item->MasterID].Form == MCComponentForm::Engine; });

    // Port fix: a mech without an engine item (the original dereferenced null) counts as undamaged.
    if (engine != items.end() && !(*engine)->Stats.empty() && (*engine)->Stats.front()->Hits != 0)
    {
        return MCRefusal::EngineDamaged;
    }

    for (const auto& location : mech.Internals)
    {
        if (location.CurArmor == 0)
        {
            return MCRefusal::LocationDestroyed;
        }
    }

    return MCRefusal::None;
}

auto MCDeploy::Lift(MCLogPart& part) -> MCRefusal
{
    if (part.LocalPart == 0)
    {
        return MCRefusal::NotOwn;
    }

    if (Locked())
    {
        return MCRefusal::Locked;
    }

    if (const MCRefusal refusal = CantDrop(part); refusal != MCRefusal::None)
    {
        return refusal;
    }

    MarkInDrop(part, true);
    return MCRefusal::None;
}

auto MCDeploy::Unlift(MCLogPart& part) -> void
{
    MarkInDrop(part, false);
}

auto MCDeploy::PickUp(MCLogPart& part, std::optional<size_t> slot) -> MCRefusal
{
    if (!slot.has_value())
    {
        return Lift(part);
    }

    if (part.LocalPart == 0)
    {
        return MCRefusal::NotOwn;
    }

    if (Locked())
    {
        return MCRefusal::Locked;
    }

    if (!TakeOut(*slot))
    {
        return MCRefusal::NoSlot;
    }

    MarkInDrop(part, true);
    return MCRefusal::None;
}

auto MCDeploy::PutDown(MCLogPart& part, std::optional<size_t> slot) -> MCRefusal
{
    const MCRefusal refusal = slot.has_value() ? Place(part, *slot) : MCRefusal::NoSlot;

    if (refusal != MCRefusal::None)
    {
        Unlift(part);
    }

    return refusal;
}

auto MCDeploy::HeldGroup() -> std::optional<size_t>
{
    for (size_t group = 0; group < GroupKeys.size(); group++)
    {
        if ((MCInput::GetAsyncKeyState(GroupKeys[group]) & KeyHeld) != 0 || MCRmlLayer::Held(GroupKeycodes[group]))
        {
            return group;
        }
    }

    return std::nullopt;
}

auto MCDeploy::RefusalString(MCRefusal refusal) -> std::optional<uint32_t>
{
    switch (refusal)
    {
        case MCRefusal::TooHeavy:
            return TooHeavyString;
        case MCRefusal::EngineDamaged:
            return EngineDamagedString;
        case MCRefusal::LocationDestroyed:
            return LocationDestroyedString;
        case MCRefusal::None:
        case MCRefusal::NoSlot:
        case MCRefusal::NotOwn:
        case MCRefusal::Locked:
            break;
    }

    return std::nullopt;
}

auto MCDeploy::Place(MCLogPart& part, size_t slot) -> MCRefusal
{
    // Port-only (the WIP 15 review): a match's ready lock holds the drop as Lift and the take-outs do; nothing goes in
    // after BEGIN MISSION has told the others it's ready.
    if (Locked())
    {
        return MCRefusal::Locked;
    }

    TheRevision++;
    const MCLogistics::DeploySlot& deploy = DeploySlotOf(slot);
    const bool filled = deploy.Unit > -1 || deploy.Vehicle > -1;
    const bool placed = filled ? PlaceOverOccupant(part, slot) : PlaceInEmpty(part, slot);
    // Port-only (Redux HD; the release 16 review): the drop's tons told whatever the placing did (one refused over
    // another unit has taken that one out), so the other players' pool weighs it.
    TellCoopDrop();
    return placed ? MCRefusal::None : MCRefusal::TooHeavy;
}

auto MCDeploy::Send(MCLogPart& part, std::optional<size_t> group) -> MCRefusal
{
    // Port-only (the WIP 15 review): as Place's.
    if (Locked())
    {
        return MCRefusal::Locked;
    }

    const size_t from = group.value_or(0);
    const size_t to = group.has_value() ? *group + 1 : Groups;

    for (size_t lance = from; lance < to; lance++)
    {
        for (size_t place = 0; place < GroupSlots; place++)
        {
            const size_t slot = lance * GroupSlots + place;

            if (!Open(slot))
            {
                // Any group: the slots the player can fill may have gaps; the group asked for ends at its first.
                // Port-only (Redux HD): not co-op's third lance, whose first slots are the other player's.
                if (!group.has_value() || MCCoopIds::Played())
                {
                    continue;
                }

                break;
            }

            const MCLogistics::DeploySlot& deploy = DeploySlotOf(slot);

            if (deploy.Unit != -1 || deploy.Vehicle != -1)
            {
                continue;
            }

            TheRevision++;
            const bool placed = PlaceInEmpty(part, slot);
            // Port-only (Redux HD): as Place's.
            TellCoopDrop();

            if (!placed)
            {
                Unlift(part);
                return MCRefusal::TooHeavy;
            }

            return MCRefusal::None;
        }
    }

    // Port fix (OB-083): with no group asked for and no free slot the original searched a fourth group past the end of
    // the slot tables.
    Unlift(part);
    return MCRefusal::NoSlot;
}

auto MCDeploy::TakeOut(size_t slot) -> bool
{
    if (!Open(slot))
    {
        return false;
    }

    if (const MCLogistics::DeploySlot& deploy = DeploySlotOf(slot); deploy.Unit < 0 && deploy.Vehicle < 0)
    {
        return false;
    }

    Empty(slot);
    return true;
}

auto MCDeploy::LeaveDrop(MCLogPart& part) -> void
{
    if (const std::optional<size_t> slot = SlotOf(part); slot.has_value())
    {
        Empty(*slot);
        return;
    }

    // In no slot (marked as it was carried): it and its pilot unmarked.
    Unlift(part);
}

auto MCDeploy::CanBegin() -> bool
{
    if (CurDeployTonnage < 1)
    {
        return false;
    }

    return !((MaxDeployTonnage < TeamTons() || !Logistics().RequiredAssigned()) && LimitHolds());
}

auto MCDeploy::Begin() -> MCBegin
{
    // Said ready already: a match's button takes no more presses, as 1998's (another would send the ready word and its
    // line again); a co-op player's takes it back.
    if (Locked())
    {
        return PickAgain() ? MCBegin::PickedAgain : MCBegin::Held;
    }

    if (!CanBegin())
    {
        return MCBegin::Refused;
    }

    if (MultiPlayer() == nullptr)
    {
        // Everything the player owns must be within the unit limit (a mission's salvage can take it past).
        if (NumUnits() > MaxUnits())
        {
            return MCBegin::TooManyUnits;
        }

        Logistics().SaveThenLaunch([]
                                   { Mission()->RequestScenario(Mission()->Scenarios[Mission()->CurrentScenario]); });
        return MCBegin::Ready;
    }

    // Port-only (Redux HD; the workspace's SPEC-coop.md, "Between missions"): a co-op host's own seat, a change of it
    // waiting (MCPlanningActions::Tend sends it at most every quarter second), sent before it readies: sending reads the
    // seat back and puts its drop back, which a locked drop refuses. A guest's slider's last place waits so too.
    MCPlanningActions::SendWaiting();
    SetLocked(true);
    // Port-only (Redux HD): a co-op guest's orders not yet answered can still change its force, and its drop with it: the
    // mission mustn't start on it till they are.
    TheReadyWaits = MCPlanningActions::Waiting();

    if (!TheReadyWaits)
    {
        SayReady();
    }

    return MCBegin::Ready;
}

auto MCDeploy::TooManyUnitsText() -> std::string
{
    const int32_t units = NumUnits();
    const int32_t most = MaxUnits();
    return MCFormatPrintf(LoadGameString(TooManyUnitsString, StringLength).c_str(), units, most, units - most);
}

auto MCDeploy::Locked() -> bool
{
    return TheLock;
}

auto MCDeploy::CanPickAgain() -> bool
{
    const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
    return TheLock && !TheUnreadyAsked && game != nullptr && MCCoopIds::Played() && !game->PrepareScenarioReceived &&
           !game->InMission;
}

auto MCDeploy::PickAgain() -> bool
{
    if (!CanPickAgain())
    {
        return false;
    }

    // The host's game starts the mission, so its own player is unready at once. A guest's asks first, its drop as it
    // was ready till the answer: the start may be on its way, and every game plays the drops it has then. (One not yet
    // said to be ready has nothing to ask: the start waits for it.)
    if (MultiPlayer()->IsHost || TheReadyWaits)
    {
        Unready();
        return true;
    }

    TheUnreadyAsked = true;
    TheRevision++;
    MultiPlayer()->SendCoopUnready(MultiPlayer()->ServerID);
    return true;
}

auto MCDeploy::ReadyOnceAnswered() -> void
{
    if (!TheReadyWaits || MCPlanningActions::Waiting())
    {
        return;
    }

    TheReadyWaits = false;

    if (CanBegin())
    {
        SayReady();
        return;
    }

    SDL_Log("Co-op drop: this player's drop can't begin once its orders are answered; it picks again");
    Unready();
}

auto MCDeploy::PickAgainAnswered() -> void
{
    if (!TheUnreadyAsked || !TheLock || MultiPlayer()->PrepareScenarioReceived)
    {
        SDL_Log("Co-op drop: the host's word to pick again comes too late, or wasn't asked for");
        return;
    }

    Unready();
}

auto MCDeploy::SetLocked(bool locked) -> void
{
    TheLock = locked;
    // (A drop locked again as its seat is replaced, PutBackKept, still awaits its answer, or its orders'.)
    TheUnreadyAsked = TheUnreadyAsked && locked;
    TheReadyWaits = TheReadyWaits && locked;
    TheRevision++;
}

auto MCDeploy::Revision() -> uint64_t
{
    return TheRevision;
}

auto MCDeploy::Changed() -> void
{
    TheRevision++;
}

auto MCDeploy::Keep(int32_t mission) -> void
{
    const MCLogistics& logistics = Logistics();
    MCKeptDrop kept{.Mission = mission};

    for (size_t slot = 0; slot < Slots; slot++)
    {
        const MCLogistics::DeploySlot& deploy = DeploySlotOf(slot);

        if (std::shared_ptr<MCLogMech> mech;
            deploy.Unit >= 0 && logistics.ForceMechList->GetMechInfo(deploy.Unit, mech) == 0)
        {
            kept.Units[slot] = MCKeptUnit{.Mech = true, .Key = MechKey(logistics, *mech)};
        }
        else if (std::shared_ptr<MCLogVehicle> vehicle;
                 deploy.Unit < 0 && deploy.Vehicle >= 0 &&
                 logistics.ForceVehicleList->GetVehicleInfo(deploy.Vehicle, vehicle) == 0)
        {
            kept.Units[slot] = MCKeptUnit{.Mech = false, .Key = VehicleKey(*vehicle)};
        }
    }

    TheKeptDrop = kept;
}

auto MCDeploy::KeptDrop() -> const std::optional<MCKeptDrop>&
{
    return TheKeptDrop;
}

auto MCDeploy::PutKeptDrop(MCKeptDrop drop) -> void
{
    TheKeptDrop = std::move(drop);
}

auto MCDeploy::Kept(int32_t mission) -> bool
{
    return TheKeptDrop.has_value() && TheKeptDrop->Mission == mission;
}

namespace MCDeploy
{
    namespace
    {
        /// <summary><see cref="PutBackKept"/>'s units put back into their slots, the drop not locked.</summary>
        bool PutBackUnits()
        {
            MCLogistics& logistics = Logistics();
            // The drop's tons from its slots (none, as the load left them).
            CountTons();

            for (size_t slot = 0; slot < Slots; slot++)
            {
                const std::optional<MCKeptUnit>& kept = TheKeptDrop->Units[slot];

                if (!kept.has_value())
                {
                    continue;
                }

                const std::shared_ptr<MCLogPart> part =
                    kept->Mech ? std::shared_ptr<MCLogPart>(Waiting(logistics.ForceMechList->Mechs, kept->Key,
                                                                    [&logistics](const MCLogMech& mech)
                                                                    { return MechKey(logistics, mech); }))
                               : Waiting(logistics.ForceVehicleList->Vehicles, kept->Key, VehicleKey);
                // One that doesn't go back takes the rest out again: the drop empty, as REPLAY MISSION leaves it.
                const auto notBack = [&kept, slot](const char* why)
                {
                    SDL_Log("MCDeploy: mission %d's drop not put back: slot %zu's unit (%s) %s", TheKeptDrop->Mission,
                            slot, kept->Key.c_str(), why);

                    for (size_t placed = 0; placed < slot; placed++)
                    {
                        TakeOut(placed);
                    }

                    return false;
                };

                if (part == nullptr)
                {
                    return notBack("isn't in the force");
                }

                if (!Open(slot))
                {
                    return notBack("has its slot shut");
                }

                if (Lift(*part) != MCRefusal::None)
                {
                    return notBack("can't drop");
                }

                if (Place(*part, slot) != MCRefusal::None)
                {
                    Unlift(*part);
                    return notBack("is over the limit");
                }
            }

            return true;
        }
    }
}

auto MCDeploy::PutBackKept() -> bool
{
    if (!TheKeptDrop.has_value())
    {
        return false;
    }

    // Port-only (Redux HD; the release 16 review): a ready co-op player's seat replaced (the host's answer to an order
    // sent before READY) has its drop put back still ready: the lock lifted while the units go back (Lift and Place
    // refuse a locked drop), the other players told only where it ends. One that doesn't go back leaves the player
    // not ready with the drop empty, as a team over the pool does (TeamChanged), never ready with nothing in it.
    const bool ready = Locked();
    TheLock = false;
    TheQuiet = true;
    const bool back = PutBackUnits();
    TheQuiet = false;

    if (!ready)
    {
        TellCoopDrop();
        return back;
    }

    if (back)
    {
        SetLocked(true);
        TellCoopDrop();
        return true;
    }

    SDL_Log("Co-op drop: this ready player's drop didn't go back as its seat was replaced; it picks again");
    Unready();
    return false;
}
