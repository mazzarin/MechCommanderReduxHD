#include "stdafx.h"
#include "main/MCLogMech.h"
#include "logistics/MCPurProfile.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "object/MCBattleMech.h"

MCLogPart::MCLogPart() = default;

MCLogPart::~MCLogPart() = default;

MCLogPart::MCLogPart(const MCLogPart& other)
    : std::enable_shared_from_this<MCLogPart>()
    , MCLogPartFacts(other)
    , Inventory(other.Inventory != nullptr ? other.Inventory->Copied() : nullptr)
{
}

MCLogMech::MCLogMech()
{
    PartType = 1;
}

MCLogMech::~MCLogMech()
{
    Inventory.reset();
}

MCLogMech::MCLogMech(const MCLogMech& other) = default;

auto MCLogMech::Copied() const -> std::shared_ptr<MCLogMech>
{
    // (The copying constructor is the class's own: make_shared can't reach it.)
    const std::shared_ptr<MCLogMech> copy(new MCLogMech(*this));
    copy->PilotIndex = -1;
    copy->NetworkPilot.reset();
    return copy;
}

auto MCLogMech::CalcPilotModifier() -> int32_t
{
    // (A match's teammate's is no hired one: MCLogistics::AddMechFromNetworkMessage.)
    std::shared_ptr<MCLogWarrior> warrior = NetworkPilot.lock();

    if (warrior == nullptr &&
        (PilotIndex < 0 || GlobalLog()->AssignedWarriorList->GetWarriorInfo(PilotIndex, warrior) != 0))
    {
        PilotModifier = 0;
        return 0;
    }

    // A pilot ranked below the mech's weight class costs 0x400 a step; a better one gives nothing.
    PilotModifier = std::min((warrior->Rank - LogWeightClass(CurTonnage)) * 0x400, 0);
    return PilotModifier;
}

auto MCLogMech::CalcMechCost(bool repaired) -> void
{
    ResourcePoints = BaseResourcePoints;

    for (const std::shared_ptr<MCLogInventoryItem>& item : Inventory->Items)
    {
        const MCMasterComponent& master = MasterComponentList[item->MasterID];
        const MCComponentForm form = master.Form;
        // Weapons, ammunition and equipment count only when repaired; the rest always.
        const bool fitted = form == MCComponentForm::WeaponEnergy || form == MCComponentForm::WeaponBallistic ||
                            form == MCComponentForm::WeaponMissile || form == MCComponentForm::Ammo ||
                            form == MCComponentForm::Sensor || form == MCComponentForm::Ecm ||
                            form == MCComponentForm::Probe || form == MCComponentForm::Jammer;

        if (!repaired && fitted)
        {
            continue;
        }

        for (const std::shared_ptr<MCLogInventoryStat>& stat : item->Stats)
        {
            if (stat->Hits == 0)
            {
                ResourcePoints += master.ResourcePoints;
            }
        }
    }

    uint32_t internal = 0;

    for (const ArmorPoints& points : Internals)
    {
        internal += points.CurArmor;
    }

    uint32_t armorLeft = 0;

    for (const ArmorPoints& points : Armor)
    {
        armorLeft += points.CurArmor;
    }

    ResourcePoints = static_cast<int32_t>(static_cast<uint32_t>(ResourcePoints) + internal * 0x32 + armorLeft * 0x28);
}

auto MCLogMech::CalcBR() -> int32_t
{
    // The undamaged copies' battle ratings, summed in the x87's precision, plus the chassis's, truncated.
    double rating = 0.0;

    for (const std::shared_ptr<MCLogInventoryItem>& item : Inventory->Items)
    {
        for (const std::shared_ptr<MCLogInventoryStat>& stat : item->Stats)
        {
            if (stat->Hits == 0)
            {
                rating += MasterComponentList[item->MasterID].BattleRating;
            }
        }
    }

    BattleRating = static_cast<int32_t>(static_cast<double>(ChassisBR) + rating);
    return BattleRating;
}

auto MCLogMech::InPayload(uint8_t masterID) -> bool
{
    return MCRefitRules::InPayload(MasterComponentList[masterID].Form);
}

auto MCLogMech::CountPayload() -> void
{
    float payload = 0.0f;

    for (const std::shared_ptr<MCLogInventoryItem>& item : Inventory->Items)
    {
        if (InPayload(item->MasterID))
        {
            payload += MasterComponentList[item->MasterID].Tonnage * static_cast<float>(item->Stats.size());
        }
    }

    UsedTonnage += payload - WeaponTonnage;
    WeaponTonnage = payload;
}

auto MCLogMech::TakeArrivalState() -> void
{
    for (size_t i = 0; i < Armor.size(); ++i)
    {
        Arrived.Armor[i] = Armor[i].CurArmor;
    }

    for (size_t i = 0; i < Internals.size(); ++i)
    {
        Arrived.Internals[i] = Internals[i].CurArmor;
    }

    Arrived.EngineHits = 0;

    if (Inventory == nullptr)
    {
        return;
    }

    const auto engine =
        std::ranges::find_if(Inventory->Items, [](const std::shared_ptr<MCLogInventoryItem>& item)
                             { return MasterComponentList[item->MasterID].Form == MCComponentForm::Engine; });

    if (engine != Inventory->Items.end() && !(*engine)->Stats.empty())
    {
        Arrived.EngineHits = (*engine)->Stats.front()->Hits;
    }
}

auto MCLogMech::PlaceItem(uint8_t masterID, int32_t itemNum, int32_t hits) -> void
{
    MCRefitRules::PlaceItem(ItemSlots, MasterComponentList, masterID, itemNum, hits);
}

auto MCLogMech::GetWeaponLarge(uint8_t masterID) -> bool
{
    return MCRefitRules::IsLargeWeapon(masterID);
}

auto MCLogMech::GetLargeWeaponCount(int32_t location) const -> int32_t
{
    return MCRefitRules::LargeWeapons(ItemSlots[static_cast<size_t>(location)]);
}

auto MCLogMech::GetSmallWeaponCount(int32_t location) const -> int32_t
{
    return MCRefitRules::SmallWeapons(ItemSlots[static_cast<size_t>(location)], MasterComponentList);
}

auto MCLogMech::LoadDescription(int32_t descIndex) -> void
{
    if (descIndex < 0 || !Description.empty())
    {
        return;
    }

    Description = LoadDescriptionText(DescIndex);
}

auto MCLogMech::CalcStatus() const -> float
{
    if (PilotIndex < 0 && NetworkPilot.expired())
    {
        return 0.0f;
    }

    float pilotFactor = 0.0f;
    std::shared_ptr<MCLogWarrior> warrior;

    if (!LocalPart)
    {
        warrior = NetworkPilot.lock();
    }
    else
    {
        GlobalLog()->AssignedWarriorList->GetWarriorInfo(PilotIndex, warrior);
    }

    if (warrior != nullptr)
    {
        pilotFactor = static_cast<float>(static_cast<double>(warrior->Skills[3]) * 0.02);
    }

    const float firepower = FirepowerLeft(pilotFactor);

    if (firepower == 0.0f)
    {
        return 0.0f;
    }

    const MCBodyStatus body = BodyStatus();

    if (body.Body == 0.0)
    {
        return 0.0f;
    }

    // The pilot's wounds.
    static constexpr float woundFactors[7] = {1.0f, 0.95f, 0.85f, 0.75f, 0.5f, 0.3f, 0.0f};
    float woundFactor = body.Head;

    if (warrior != nullptr)
    {
        auto wounds = static_cast<int32_t>(warrior->Wounds);
        // Port fix: wounds past the table read 0 (the original read the stack beyond it).
        woundFactor = wounds >= 0 && wounds < 7 ? woundFactors[wounds] : 0.0f;
    }

    return static_cast<float>(static_cast<double>(woundFactor) * body.Body * firepower);
}

auto MCLogMech::CalcCondition() const -> float
{
    // Any pilot's factor: the firepower's share is the same whatever it is, past none.
    constexpr float AnyPilotFactor = 1.0f;
    const float firepower = FirepowerLeft(AnyPilotFactor);

    if (firepower == 0.0f)
    {
        return 0.0f;
    }

    return static_cast<float>(BodyStatus().Body * firepower);
}

auto MCLogMech::FirepowerLeft(float pilotFactor) const -> float
{
    // The undamaged weapons' worth over all weapons' worth (0/0 without a pilot), each by the pilot's factor.
    double working = 0.0;
    double total = 0.0;

    for (const std::shared_ptr<MCLogInventoryItem>& item : Inventory->Items)
    {
        const MCMasterComponent& component = MasterComponentList[item->MasterID];

        if (!IsWeapon(component.Form) || item->Stats.empty())
        {
            continue;
        }

        int16_t value = WeaponWorth(component);

        for (const std::shared_ptr<MCLogInventoryStat>& stat : item->Stats)
        {
            if (stat->Hits == 0)
            {
                working += static_cast<double>(value) * pilotFactor;
            }

            total += static_cast<double>(value) * pilotFactor;
        }
    }

    auto firepower = static_cast<float>(working / total);
    return std::isnan(firepower) ? 0.0f : firepower;
}

auto MCLogMech::BodyStatus() const -> MCBodyStatus
{
    // The head's armor, the weaker of two torso locations, the legs' and the side torsos' armor.
    auto head = static_cast<float>(static_cast<double>(Armor[0].CurArmor) / Armor[0].MaxArmor * 0.6 + 0.4);
    double weakCurrent = Armor[1].CurArmor;
    double weakMaximum = Armor[1].MaxArmor;

    if (static_cast<double>(Armor[8].CurArmor) < weakCurrent)
    {
        weakCurrent = Armor[8].CurArmor;
        weakMaximum = Armor[8].MaxArmor;
    }

    auto legs = static_cast<float>(static_cast<double>(Armor[5].CurArmor + Armor[4].CurArmor) /
                                       (Armor[5].MaxArmor + Armor[4].MaxArmor) * 0.25 +
                                   0.75);
    double sides = static_cast<double>(Armor[9].CurArmor + Armor[10].CurArmor + Armor[3].CurArmor + Armor[2].CurArmor) /
                       (Armor[10].MaxArmor + Armor[9].MaxArmor + Armor[3].MaxArmor + Armor[2].MaxArmor) * 0.25 +
                   0.75;
    double body = sides * ((weakCurrent / weakMaximum + 1.0) * 0.5) * legs * legs * head;
    return MCBodyStatus{.Body = std::isnan(body) ? 0.0 : body, .Head = head};
}
