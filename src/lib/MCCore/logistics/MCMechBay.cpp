#include "stdafx.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCStore.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCWeaponBans.h"
#include "object/MCMasterComponent.h"
#include "main/MCLogisticsShared.h"

namespace
{
    /// <summary>The knob's track in the original's pixels.</summary>
    constexpr double TrackPixels = 61.0;

    /// <summary>A weapon's long range: the last of its ranges (MCMasterComponent::WeaponRange).</summary>
    constexpr size_t LongRangeIndex = 3;

    /// <summary>The armour or internal structure knob for <paramref name="current"/> points of <paramref name="maximum"/>.</summary>
    int32_t KnobFor(int32_t current, int32_t maximum)
    {
        return MCMechBay::KnobLeft - static_cast<int32_t>(static_cast<double>(current) / maximum *
                                                          static_cast<double>(-static_cast<float>(TrackPixels)));
    }

    /// <summary>The engine knob for engine damage <paramref name="hits"/> (0..3).</summary>
    constexpr std::array<int32_t, 4> EngineKnobs = {MCMechBay::KnobRight, 0x113, 0xff, 0xeb};

    /// <summary>Where the engine knob's levels part (a position under each is the level past it).</summary>
    constexpr int32_t EngineThreeBelow = 0xf5;
    constexpr int32_t EngineTwoBelow = 0x109;
    constexpr int32_t EngineOneBelow = 0x11d;

    /// <summary>The engine damage left with its knob at <paramref name="position"/>.</summary>
    uint8_t EngineHitsAt(int32_t position)
    {
        return position < EngineThreeBelow ? 3 : position < EngineTwoBelow ? 2 : position < EngineOneBelow ? 1 : 0;
    }

    /// <summary>A ratio of the repair order: less than the ratio when not full, by <paramref name="factor"/>.</summary>
    float Discount(float ratio, double factor)
    {
        return static_cast<float>(static_cast<double>(ratio) - static_cast<double>(ratio) * factor);
    }

    /// <summary>
    /// Puts back what knob <paramref name="points"/> repaired since <paramref name="arrived"/>, refunding it at
    /// <paramref name="cost"/>; then repairs up to <paramref name="position"/> as far as the resource points go.
    /// </summary>
    template <size_t N, typename Repair>
    int32_t MovePoints(std::array<MCLogMech::ArmorPoints, N>& points, const std::array<int32_t, N>& arrived,
                       int32_t cost, int32_t start, float scale, int32_t position, Repair repair)
    {
        const int32_t before = MCMechBay::Points(points, false);

        for (size_t i = 0; i < arrived.size(); ++i)
        {
            points[i].CurArmor = static_cast<uint8_t>(arrived[i]);
        }

        const int32_t restored = MCMechBay::Points(points, false);
        ResourcePoints = ResourcePoints + (before - restored) * cost;
        int32_t wanted;

        if (position < MCMechBay::KnobRight)
        {
            wanted = static_cast<int32_t>(static_cast<double>(position - start) / static_cast<double>(scale));
        }
        else
        {
            wanted = MCMechBay::Points(points, true) - restored;
        }

        const int32_t affordable = ResourcePoints / cost;

        if (wanted < affordable)
        {
            repair(wanted);
            ResourcePoints = ResourcePoints - cost * wanted;
            return position;
        }

        repair(affordable);
        ResourcePoints = ResourcePoints - cost * affordable;
        return static_cast<int32_t>(static_cast<double>(affordable) * static_cast<double>(scale) + start);
    }
}

int32_t MCMechBay::EngineKnob(uint8_t hits)
{
    return EngineKnobs[std::min<size_t>(hits, EngineKnobs.size() - 1)];
}

int32_t MCMechBay::SliderPlace(MCKnob knob, int32_t position)
{
    return knob == MCKnob::Engine ? EngineKnob(EngineHitsAt(position)) : std::clamp(position, KnobLeft, KnobRight);
}

int32_t MCMechBay::Points(std::span<const MCLogMech::ArmorPoints> points, bool maximum)
{
    int32_t sum = 0;

    for (const MCLogMech::ArmorPoints& location : points)
    {
        sum += maximum ? location.MaxArmor : location.CurArmor;
    }

    return sum;
}

std::shared_ptr<MCLogInventoryStat> MCMechBay::EngineOf(const MCLogMech& mech)
{
    const auto engine = std::ranges::find_if(mech.Inventory->Items, [](const std::shared_ptr<MCLogInventoryItem>& item)
                                             { return ComponentForm(item->MasterID) == MCComponentForm::Engine; });
    return engine != mech.Inventory->Items.end() ? (*engine)->Stats.front() : nullptr;
}

MCMechBay::MCKnobs MCMechBay::KnobsOf(const MCLogMech& mech)
{
    // The scales: 61 pixels over the total maximum; the starting points are where the mech arrived.
    MCKnobs knobs;
    const int32_t totalArmor = Points(mech.Armor, true);
    knobs.ArmorScale = static_cast<float>(TrackPixels / static_cast<double>(totalArmor));
    const int32_t totalInternal = Points(mech.Internals, true);
    knobs.InternalScale = static_cast<float>(TrackPixels / static_cast<double>(totalInternal));
    const MCLogMech::ArrivalState& arrived = mech.Arrived;
    knobs.ArmorStart = KnobFor(std::ranges::fold_left(arrived.Armor, 0, std::plus<>()), totalArmor);
    knobs.InternalStart = KnobFor(std::ranges::fold_left(arrived.Internals, 0, std::plus<>()), totalInternal);
    knobs.EngineStart = EngineKnob(arrived.EngineHits);
    return knobs;
}

int32_t MCMechBay::KnobAt(const MCLogMech& mech, MCKnob knob)
{
    switch (knob)
    {
        case MCKnob::Armor:
            return mech.RepairSliders.Armor;
        case MCKnob::Internal:
            return mech.RepairSliders.Internal;
        case MCKnob::Engine:
            return mech.RepairSliders.Engine;
    }

    return KnobLeft;
}

void MCMechBay::PlaceKnob(MCLogMech& mech, MCKnob knob)
{
    switch (knob)
    {
        case MCKnob::Engine:
        {
            const std::shared_ptr<MCLogInventoryStat> engine = EngineOf(mech);

            // Port fix (Redux HD): a save's 'Mech without one (another game's co-op save, refused once it's read).
            if (engine == nullptr)
            {
                return;
            }

            if (engine->Hits > MostEngineHits)
            {
                engine->Hits = MostEngineHits;
            }

            mech.RepairSliders.Engine = EngineKnob(engine->Hits);
            return;
        }
        case MCKnob::Internal:
        {
            mech.RepairSliders.Internal = KnobFor(Points(mech.Internals, false), Points(mech.Internals, true));
            return;
        }
        case MCKnob::Armor:
        {
            mech.RepairSliders.Armor = KnobFor(Points(mech.Armor, false), Points(mech.Armor, true));
            return;
        }
    }
}

void MCMechBay::PlaceKnobs(MCLogMech& mech)
{
    PlaceKnob(mech, MCKnob::Engine);
    PlaceKnob(mech, MCKnob::Armor);
    PlaceKnob(mech, MCKnob::Internal);
}

std::optional<int32_t> MCMechBay::MoveKnob(MCLogMech& mech, const MCKnobs& knobs, MCKnob knob, int32_t position)
{
    if (mech.Deployed != 0)
    {
        GlobalLog()->UndeployMech(mech);
    }

    position = std::min(position, KnobRight);
    std::optional<int32_t> last = position;
    const MCLogistics& logistics = *GlobalLog();

    switch (knob)
    {
        case MCKnob::Armor:
        {
            position = std::max(position, knobs.ArmorStart);
            mech.RepairSliders.Armor =
                MovePoints(mech.Armor, mech.Arrived.Armor, logistics.ArmorCost, knobs.ArmorStart, knobs.ArmorScale,
                           position, [&mech](int32_t points) { RepairArmor(mech, points); });
            last = position;
            break;
        }
        case MCKnob::Internal:
        {
            position = std::max(position, knobs.InternalStart);
            mech.RepairSliders.Internal =
                MovePoints(mech.Internals, mech.Arrived.Internals, logistics.InternalCost, knobs.InternalStart,
                           knobs.InternalScale, position, [&mech](int32_t points) { RepairInternal(mech, points); });
            last = position;
            break;
        }
        case MCKnob::Engine:
        {
            // (The original's inline undeploy here was never reached: the mech left the drop above.)
            const int32_t target = std::max(position, knobs.EngineStart);
            // The engine repairs in whole damage levels; each costs EngineCost.
            const int32_t cost = logistics.EngineCost;
            uint8_t& hits = EngineOf(mech)->Hits;

            // Damage level 3 (the floor) refunds what was repaired; the others are reached if the points pay.
            const auto level = [&](uint8_t to) -> bool
            {
                const int32_t change = (static_cast<int32_t>(to) - static_cast<int32_t>(hits)) * cost;

                if (to != MostEngineHits && change < 0 && ResourcePoints < -change)
                {
                    return false;
                }

                hits = to;
                ResourcePoints = ResourcePoints + change;
                return true;
            };

            const uint8_t to = EngineHitsAt(target);

            if (!level(to))
            {
                return std::nullopt;
            }

            mech.RepairSliders.Engine = EngineKnob(to);
            last = mech.RepairSliders.Engine;
            break;
        }
    }

    mech.CalcBR();
    return last;
}

namespace
{
    /// <summary>The hits <paramref name="mech"/>'s engine has; 0 with none (another player's, whose message lists no parts).</summary>
    int32_t EngineHits(const MCLogMech& mech)
    {
        const std::shared_ptr<MCLogInventoryStat> engine = MCMechBay::EngineOf(mech);
        return engine != nullptr ? static_cast<int32_t>(engine->Hits) : 0;
    }
}

int32_t MCMechBay::RestCost(const MCLogMech& mech, MCKnob knob)
{
    const MCLogistics& logistics = *GlobalLog();

    switch (knob)
    {
        case MCKnob::Armor:
            return (Points(mech.Armor, true) - Points(mech.Armor, false)) * logistics.ArmorCost;
        case MCKnob::Internal:
            return (Points(mech.Internals, true) - Points(mech.Internals, false)) * logistics.InternalCost;
        case MCKnob::Engine:
            return EngineHits(mech) * logistics.EngineCost;
    }

    return 0;
}

bool MCMechBay::StructureDamaged(const MCLogMech& mech)
{
    // The engine, the internal structure or the armor damaged.
    return EngineHits(mech) != 0 || Points(mech.Internals, false) != Points(mech.Internals, true) ||
           Points(mech.Armor, false) != Points(mech.Armor, true);
}

void MCMechBay::RepairArmor(MCLogMech& mech, int32_t points)
{
    if (points < 0)
    {
        for (auto& location : mech.Armor)
        {
            location.CurArmor = location.MaxArmor;
        }

        return;
    }

    // The head first, then point by point to the most damaged location (the cockpit, center torso and rear locations
    // count as more damaged than they are).
    int32_t headMissing = mech.Armor[0].MaxArmor - mech.Armor[0].CurArmor;

    if (headMissing != 0)
    {
        mech.Armor[0].CurArmor += static_cast<uint8_t>(points < headMissing ? points : headMissing);
        points -= headMissing;
    }

    if (points <= 0)
    {
        return;
    }

    // How much more damaged than its share each location counts (none for the arms, legs and side torsos).
    static constexpr std::array<double, 11> discount = {0.0, 0.2, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.4, 0.3, 0.3};
    std::array<float, 11> ratios = {};

    for (size_t location = 1; location < ratios.size(); ++location)
    {
        float ratio =
            static_cast<float>(static_cast<double>(mech.Armor[location].CurArmor) / mech.Armor[location].MaxArmor);
        ratios[location] = discount[location] != 0.0 && ratio < 1.0f ? Discount(ratio, discount[location]) : ratio;
    }

    size_t chosen = 1;

    for (; points != 0; --points)
    {
        for (size_t location = 1; location < ratios.size(); ++location)
        {
            if (ratios[location] < ratios[chosen])
            {
                chosen = location;
            }
        }

        uint8_t current = ++mech.Armor[chosen].CurArmor;
        uint8_t maximum = mech.Armor[chosen].MaxArmor;

        if (current < maximum)
        {
            auto ratio = static_cast<float>(static_cast<double>(current) / maximum);
            ratios[chosen] = discount[chosen] != 0.0 ? Discount(ratio, discount[chosen]) : ratio;
        }
        else
        {
            ratios[chosen] = 1.0f;
        }
    }
}

void MCMechBay::RepairInternal(MCLogMech& mech, int32_t points)
{
    if (points < 0)
    {
        for (auto& location : mech.Internals)
        {
            location.CurArmor = location.MaxArmor;
        }

        return;
    }

    // Point by point to the most damaged location (weighted like the armor).
    static constexpr std::array<double, 8> discount = {0.3, 0.5, 0.2, 0.2, 0.0, 0.0, 0.4, 0.4};
    std::array<float, 8> ratios = {};

    for (size_t location = 0; location < ratios.size(); ++location)
    {
        ratios[location] = static_cast<float>(static_cast<double>(mech.Internals[location].CurArmor) /
                                              mech.Internals[location].MaxArmor);

        if (discount[location] != 0.0 && ratios[location] < 1.0f)
        {
            ratios[location] = Discount(ratios[location], discount[location]);
        }
    }

    size_t chosen = 1;

    for (; points > 0; --points)
    {
        for (size_t location = 0; location < ratios.size(); ++location)
        {
            if (ratios[location] < ratios[chosen])
            {
                chosen = location;
            }
        }

        uint8_t current = ++mech.Internals[chosen].CurArmor;
        uint8_t maximum = mech.Internals[chosen].MaxArmor;

        if (current < maximum)
        {
            auto ratio = static_cast<float>(static_cast<double>(current) / maximum);
            ratios[chosen] = discount[chosen] != 0.0 ? Discount(ratio, discount[chosen]) : ratio;
        }
        else
        {
            ratios[chosen] = 1.0f;
        }
    }
}

bool MCMechBay::RepairAll(MCLogMech& mech)
{
    // The engine level by level, then internal structure, then armor, as far as the resource points go.
    if (mech.Deployed != 0)
    {
        GlobalLog()->UndeployMech(mech);
    }

    const MCLogistics& logistics = *GlobalLog();
    bool shortOfPoints = false;
    std::shared_ptr<MCLogInventoryStat> engine = EngineOf(mech);
    const int32_t engineCost = logistics.EngineCost;

    while (engine->Hits != 0 && !shortOfPoints)
    {
        if (ResourcePoints < engineCost)
        {
            shortOfPoints = true;
            break;
        }

        ResourcePoints = ResourcePoints - engineCost;
        --engine->Hits;
        mech.Status = 0;
    }

    // The internal structure, then the armour, each wholly if the points pay, else as far as they go.
    const auto repair = [&shortOfPoints](int32_t missing, int32_t cost, const std::function<void(int32_t)>& points)
    {
        if (shortOfPoints)
        {
            return;
        }

        int32_t repaired = missing;

        if (ResourcePoints < repaired * cost)
        {
            repaired = ResourcePoints / cost;
            points(repaired);
            shortOfPoints = true;
        }
        else
        {
            points(-1);
        }

        ResourcePoints = ResourcePoints - cost * repaired;
    };

    repair(Points(mech.Internals, true) - Points(mech.Internals, false), logistics.InternalCost,
           [&mech](int32_t points) { RepairInternal(mech, points); });
    repair(Points(mech.Armor, true) - Points(mech.Armor, false), logistics.ArmorCost,
           [&mech](int32_t points) { RepairArmor(mech, points); });
    PlaceKnob(mech, MCKnob::Armor);
    PlaceKnob(mech, MCKnob::Internal);
    PlaceKnob(mech, MCKnob::Engine);
    // Port-only (Redux HD): the rating counted again, as MoveKnob's: the engine mended is one of the payload's copies.
    mech.CalcBR();
    return shortOfPoints;
}

std::vector<std::shared_ptr<MCLogMech>> MCMechBay::ForceToRepair()
{
    std::vector<std::shared_ptr<MCLogMech>> damaged;

    for (const std::shared_ptr<MCLogMech>& mech : GlobalLog()->ForceMechList->Mechs)
    {
        if (mech->LocalPart != 0 && StructureDamaged(*mech))
        {
            damaged.push_back(mech);
        }
    }

    return damaged;
}

bool MCMechBay::RepairEach(const std::vector<std::shared_ptr<MCLogMech>>& mechs)
{
    // NOLINTNEXTLINE(readability-use-anyofallof): each mech leaves the drop as it's tried
    for (const std::shared_ptr<MCLogMech>& mech : mechs)
    {
        OutOfDrop(*mech);

        if (RepairAll(*mech))
        {
            return true;
        }
    }

    return false;
}

bool MCMechBay::IsPart(uint8_t masterID)
{
    const MCComponentForm form = ComponentForm(masterID);
    return IsWeapon(form) || IsEquipment(form) || form == MCComponentForm::Jammer;
}

bool MCMechBay::ItemsDamaged(const MCLogMech& mech)
{
    // Any weapon, equipment or jammer copy damaged.
    for (const std::shared_ptr<MCLogInventoryItem>& item : mech.Inventory->Items)
    {
        if (!IsPart(item->MasterID))
        {
            continue;
        }

        for (const std::shared_ptr<MCLogInventoryStat>& stat : item->Stats)
        {
            if (stat->Hits != 0)
            {
                return true;
            }
        }
    }

    return false;
}

std::string MCMechBay::Refit(MCLogMech& mech, std::vector<std::shared_ptr<MCLogInventoryItem>>& used)
{
    // Replace every damaged copy from the component inventory; list the ones missing.
    if (mech.Deployed != 0)
    {
        GlobalLog()->UndeployMech(mech);
    }

    std::string missing;

    for (const std::shared_ptr<MCLogInventoryItem>& item : mech.Inventory->Items)
    {
        MCComponentForm form = ComponentForm(item->MasterID);

        for (const std::shared_ptr<MCLogInventoryStat>& stat : item->Stats)
        {
            if (!IsWeapon(form) && !IsEquipment(form))
            {
                if (form != MCComponentForm::Engine && stat->Hits != 0)
                {
                    stat->Hits = 0;
                }

                continue;
            }

            if (stat->Hits == 0)
            {
                continue;
            }

            MCInventoryList& components = *GlobalLog()->ComponentInventory;
            std::shared_ptr<MCLogInventoryItem> stockItem =
                components.GetItemInfo(components.GetIndexFromMasterID(item->MasterID));

            if (stockItem == nullptr || stockItem->Count == 0)
            {
                // Port fix: the name comes from the mech's own item when the inventory has none (the original read
                // the name through the null item).
                const std::string& name = stockItem != nullptr ? stockItem->Name : item->Name;
                missing += missing.empty() ? name : std::format(",{}", name);
                continue;
            }

            --stockItem->Count;
            used.push_back(stockItem);
            stat->Hits = 0;
        }
    }

    GlobalLog()->ReIndexInventory();
    // Port-only (Redux HD): the rating counted again, as Fit's and TakeOut's (1998's repair screen counted it at each
    // paint), so COMBAT EFFECTIVENESS shows the copies mended at once.
    mech.CalcBR();
    return missing;
}

void MCMechBay::StripUnrepaired(MCLogMech& mech)
{
    MCInventoryList& inventory = *mech.Inventory;

    // The position of item (-1 when it is no longer in the inventory).
    auto positionOf = [&](const MCLogInventoryItem& item)
    {
        const auto found = std::ranges::find_if(inventory.Items, [&](const std::shared_ptr<MCLogInventoryItem>& entry)
                                                { return entry.get() == &item; });
        return found != inventory.Items.end() ? static_cast<int32_t>(found - inventory.Items.begin()) : -1;
    };

    // The item after item in the inventory, or null.
    auto following = [&](const MCLogInventoryItem& item) -> std::shared_ptr<MCLogInventoryItem>
    {
        const int32_t position = positionOf(item);
        return position >= 0 ? inventory.GetItemInfo(position + 1) : nullptr;
    };

    for (std::shared_ptr<MCLogInventoryItem> item = inventory.GetItemInfo(0); item != nullptr; item = following(*item))
    {
        const MCComponentForm form = ComponentForm(item->MasterID);

        if (!IsWeapon(form) && !IsEquipment(form))
        {
            continue;
        }

        // Every damaged copy the player could not replace leaves the mech.
        size_t copy = 0;

        while (copy < item->Stats.size())
        {
            const MCLogInventoryStat& stat = *item->Stats[copy];

            if (stat.Hits == 0)
            {
                ++copy;
                continue;
            }

            const uint8_t masterID = item->MasterID;

            // Original behaviour (OB-081): the loop moves on to the next item before the removal and walks its
            // stats whatever its form.
            if (item->Count == 1)
            {
                item = following(*item);
            }

            const float tonnage = FittedTons(masterID);

            if (UsesAmmo(masterID))
            {
                inventory.RemoveItem(MasterComponentList[masterID].AmmoMasterId, -1);
            }

            mech.UsedTonnage -= tonnage;
            mech.WeaponTonnage -= tonnage;
            inventory.Lift(masterID, copy);

            // Port fix (OB-081): when the ammunition removed was the item the walk moved on to, the original went on
            // reading it after it was freed; the walk ends there.
            if (item != nullptr && positionOf(*item) < 0)
            {
                item = nullptr;
            }

            if (item == nullptr)
            {
                break;
            }

            copy = 0;
        }

        if (item == nullptr)
        {
            break;
        }
    }

    // Port-only (Redux HD): the rating counted again, as Refit's (its ammunition went with each weapon).
    mech.CalcBR();
}

std::vector<std::shared_ptr<MCLogMech>> MCMechBay::ForceToRefit()
{
    std::vector<std::shared_ptr<MCLogMech>> damaged;

    for (const std::shared_ptr<MCLogMech>& mech : GlobalLog()->ForceMechList->Mechs)
    {
        if (mech->LocalPart != 0 && ItemsDamaged(*mech))
        {
            damaged.push_back(mech);
        }
    }

    return damaged;
}

std::vector<std::vector<std::string>> MCMechBay::RefitEach(const std::vector<std::shared_ptr<MCLogMech>>& mechs,
                                                           bool strip)
{
    constexpr char NameSeparator = ',';
    std::vector<std::vector<std::string>> missing;

    for (const std::shared_ptr<MCLogMech>& mech : mechs)
    {
        OutOfDrop(*mech);
        std::vector<std::shared_ptr<MCLogInventoryItem>> used;
        const std::string names = Refit(*mech, used);
        std::vector<std::string>& parts = missing.emplace_back();

        for (size_t start = 0; start < names.size();)
        {
            const size_t end = std::min(names.find(NameSeparator, start), names.size());
            parts.push_back(names.substr(start, end - start));
            start = end + 1;
        }

        if (strip)
        {
            StripUnrepaired(*mech);
        }
    }

    GlobalLog()->ReIndexInventory();
    return missing;
}

MCMechBay::MCRefitPlan MCMechBay::PlanRefit(const std::vector<std::shared_ptr<MCLogMech>>& mechs)
{
    MCRefitPlan plan;

    // What is left to take as the mechs go: each master component's spares, and the store's count of it (below zero:
    // no limit), in the order Refit takes the spares.
    std::map<uint8_t, int32_t> spares;

    for (const std::shared_ptr<MCLogInventoryItem>& spare : GlobalLog()->ComponentInventory->Items)
    {
        // The first of a kind, as Refit takes it (GetIndexFromMasterID).
        spares.try_emplace(spare->MasterID, std::max(spare->Count, 0));
    }

    const std::vector<std::shared_ptr<MCLogInventoryItem>> store = MCStore::ListedParts();
    std::map<uint8_t, int32_t> storeLeft;

    for (const std::shared_ptr<MCLogInventoryItem>& part : store)
    {
        storeLeft.try_emplace(part->MasterID, part->Count);
    }

    for (const std::shared_ptr<MCLogMech>& mech : mechs)
    {
        if (mech == nullptr || !ItemsDamaged(*mech))
        {
            continue;
        }

        plan.Damaged = true;
        MCRefitDrop drop{.Mech = mech};
        MCRefitDrop unspared{.Mech = mech};

        for (const std::shared_ptr<MCLogInventoryItem>& item : mech->Inventory->Items)
        {
            const MCComponentForm form = ComponentForm(item->MasterID);

            if (!IsWeapon(form) && !IsEquipment(form))
            {
                continue;
            }

            for (const std::shared_ptr<MCLogInventoryStat>& stat : item->Stats)
            {
                if (stat->Hits == 0)
                {
                    continue;
                }

                if (int32_t& spare = spares[item->MasterID]; spare > 0)
                {
                    --spare;
                    continue;
                }

                unspared.Parts.push_back(item->Name);
                const auto left = storeLeft.find(item->MasterID);

                if (left == storeLeft.end() || left->second == 0)
                {
                    drop.Parts.push_back(item->Name);
                    continue;
                }

                if (left->second > 0)
                {
                    --left->second;
                }

                const int32_t each = MasterComponentList[item->MasterID].ResourcePoints;
                plan.Cost += each;
                const auto buy = std::ranges::find_if(plan.Buys, [&item](const MCRefitBuy& planned)
                                                      { return planned.StorePart->MasterID == item->MasterID; });

                if (buy != plan.Buys.end())
                {
                    ++buy->Count;
                    continue;
                }

                const auto part = std::ranges::find_if(store, [&item](const std::shared_ptr<MCLogInventoryItem>& sold)
                                                       { return sold->MasterID == item->MasterID; });
                plan.Buys.push_back(MCRefitBuy{.StorePart = *part, .Count = 1, .Each = each});
            }
        }

        if (!drop.Parts.empty())
        {
            plan.Drops.push_back(std::move(drop));
        }

        if (!unspared.Parts.empty())
        {
            plan.Unspared.push_back(std::move(unspared));
        }
    }

    return plan;
}

std::string MCMechBay::RefitQuote(const MCRefitPlan& plan)
{
    const auto parts = [](const std::vector<MCRefitDrop>& drops)
    {
        return std::accumulate(drops.begin(), drops.end(), size_t{0},
                               [](size_t sum, const MCRefitDrop& drop) { return sum + drop.Parts.size(); });
    };

    const int32_t bought = std::accumulate(plan.Buys.begin(), plan.Buys.end(), 0,
                                           [](int32_t sum, const MCRefitBuy& buy) { return sum + buy.Count; });
    return std::format("{}{}/{}/{}/{}", plan.Cost, plan.Cost > ResourcePoints ? "-" : "", bought, parts(plan.Drops),
                       parts(plan.Unspared));
}

void MCMechBay::BuyForRefit(const MCRefitPlan& plan)
{
    for (const MCRefitBuy& buy : plan.Buys)
    {
        std::shared_ptr<MCLogInventoryItem> spare;
        MCStore::BuyParts(*buy.StorePart, buy.Count, buy.Each, spare);
    }
}

MCMechBay::MCRefitAsk MCMechBay::RefitAsks(const MCRefitPlan& plan)
{
    if (!plan.Damaged)
    {
        return MCRefitAsk::Nothing;
    }

    if (plan.Cost > ResourcePoints)
    {
        return MCRefitAsk::Strip;
    }

    return plan.Cost == 0 && plan.Drops.empty() ? MCRefitAsk::AtOnce : MCRefitAsk::Buy;
}

void MCMechBay::RefitAnswered(const std::vector<std::shared_ptr<MCLogMech>>& mechs, const MCRefitPlan& plan, bool ok)
{
    switch (RefitAsks(plan))
    {
        case MCRefitAsk::Nothing:
            break;
        case MCRefitAsk::AtOnce:
            static_cast<void>(RefitEach(mechs, false));
            break;
        case MCRefitAsk::Strip:
            static_cast<void>(RefitEach(mechs, ok));
            break;
        case MCRefitAsk::Buy:
        {
            if (ok)
            {
                BuyForRefit(plan);
                static_cast<void>(RefitEach(mechs, true));
            }

            break;
        }
    }
}

float MCMechBay::FittedTons(uint8_t masterID)
{
    return MCRefitRules::FittedTons(MasterComponentList, masterID);
}

std::optional<MCMechBay::MCFitList> MCMechBay::FitListOf(uint8_t masterID)
{
    const MCMasterComponent& component = MasterComponentList[masterID];

    if (IsWeapon(component.Form))
    {
        const float range = component.WeaponRange[LongRangeIndex];
        return range < ShortRangeUnder    ? MCFitList::ShortRange
               : range < MediumRangeUnder ? MCFitList::MediumRange
                                          : MCFitList::LongRange;
    }

    return IsEquipment(component.Form) ? std::optional(MCFitList::Equipment) : std::nullopt;
}

std::vector<size_t> MCMechBay::DamageOrder(std::span<const float> damages)
{
    std::vector<size_t> order(damages.size());
    std::ranges::iota(order, size_t{0});

    // The original's exchange sort: each place swaps in every later one of lower damage, as it is found.
    for (size_t i = 0; i + 1 < order.size(); ++i)
    {
        for (size_t j = i + 1; j < order.size(); ++j)
        {
            if (damages[order[j]] < damages[order[i]])
            {
                std::swap(order[i], order[j]);
            }
        }
    }

    return order;
}

std::vector<MCMechBay::MCFittedCopy> MCMechBay::FittedCopies(const MCLogPart& unit)
{
    constexpr size_t Lists = static_cast<size_t>(MCFitList::Equipment) + 1;
    std::array<std::vector<MCFittedCopy>, Lists> lists;

    for (const std::shared_ptr<MCLogInventoryItem>& item : unit.Inventory->Items)
    {
        if (const std::optional<MCFitList> list = FitListOf(item->MasterID); list.has_value())
        {
            for (const std::shared_ptr<MCLogInventoryStat>& copy : item->Stats)
            {
                lists[static_cast<size_t>(*list)].push_back({.Item = item, .Copy = copy});
            }
        }
    }

    std::vector<MCFittedCopy> copies;

    for (size_t list = 0; list < Lists; ++list)
    {
        const std::vector<MCFittedCopy>& listed = lists[list];

        if (list == static_cast<size_t>(MCFitList::Equipment))
        {
            copies.insert(copies.end(), listed.begin(), listed.end());
            continue;
        }

        std::vector<float> damages;
        damages.reserve(listed.size());

        for (const MCFittedCopy& copy : listed)
        {
            damages.push_back(MasterComponentList[copy.Item->MasterID].Damage);
        }

        for (const size_t at : DamageOrder(damages))
        {
            copies.push_back(listed[at]);
        }
    }

    return copies;
}

MCMechBay::MCFit MCMechBay::WhyNotFit(uint8_t masterID, float tonnage, MCOptionalRef<const MCLogMech> selected)
{
    if (!selected.has_value())
    {
        return MCFit::NoMech;
    }

    const MCLogMech& mech = *selected;
    uint32_t forms = 0;

    for (const std::shared_ptr<MCLogInventoryItem>& mounted : mech.Inventory->Items)
    {
        forms |= MCRefitRules::FormBit(ComponentForm(mounted->MasterID));
    }

    // Port: nothing a match's weapon bans ban (MCWeaponBans.h).
    return MCRefitRules::WhyNotFit(MasterComponentList[masterID], tonnage,
                                   {.FreeTons = static_cast<double>(mech.CurTonnage) - mech.UsedTonnage,
                                    .NameIndex = mech.NameIndex,
                                    .Forms = forms},
                                   MCComponentBanned(masterID, MCPlayedWeaponBans()));
}

bool MCMechBay::Fit(MCLogMech& mech, uint8_t masterID)
{
    if (mech.Deployed != 0)
    {
        GlobalLog()->UndeployMech(mech);
    }

    const MCMasterComponent& component = MasterComponentList[masterID];
    const bool withAmmo = UsesAmmo(masterID);
    double tons = component.Tonnage;

    if (withAmmo)
    {
        tons += MasterComponentList[component.AmmoMasterId].Tonnage;
    }

    if (tons > static_cast<double>(mech.CurTonnage) - mech.UsedTonnage)
    {
        return false;
    }

    mech.Inventory->AddItem(masterID, mech.Inventory->CreateStat(masterID, 0, 1, 1, 0xff), false);

    if (withAmmo)
    {
        mech.Inventory->AddItem(component.AmmoMasterId, mech.Inventory->CreateStat(masterID, 0, 0, -1, 0xff), false);
    }

    const auto added = static_cast<float>(tons);
    mech.UsedTonnage += added;
    mech.WeaponTonnage += added;
    mech.CalcBR();
    return true;
}

bool MCMechBay::FitSpare(MCLogMech& mech, MCLogInventoryItem& part)
{
    if (--part.Count == 0)
    {
        GlobalLog()->ReIndexInventory();
    }

    if (Fit(mech, part.MasterID))
    {
        return true;
    }

    ++part.Count;
    GlobalLog()->ReIndexInventory();
    return false;
}

namespace
{
    /// <summary>
    /// <see cref="MCMechBay::TakeOut"/>'s: the copy of part <paramref name="masterID"/> that <paramref name="at"/> finds
    /// among its copies in <paramref name="mech"/> (their end: none) taken out; <paramref name="itemNum"/> its number.
    /// </summary>
    template <class At>
    std::optional<MCMechBay::MCTaken> TakeOutAt(MCLogMech& mech, uint8_t masterID, uint8_t itemNum, At at)
    {
        MCInventoryList& inventory = *mech.Inventory;
        std::optional<MCInventoryList::MCLifted> copy;

        if (const std::shared_ptr<MCLogInventoryItem> held =
                inventory.GetItemInfo(inventory.GetIndexFromMasterID(masterID));
            held != nullptr)
        {
            copy = inventory.Lift(masterID, static_cast<size_t>(at(held->Stats) - held->Stats.begin()));
        }

        if (!copy.has_value())
        {
            SDL_Log("MCMechBay: %s holds no copy %u of part %u to take out", mech.FileName.c_str(), itemNum, masterID);
            return std::nullopt;
        }

        const float tonnage = MCMechBay::FittedTons(masterID);
        mech.UsedTonnage -= tonnage;
        mech.WeaponTonnage -= tonnage;
        MCMechBay::MCTaken taken{
            .MasterID = masterID, .ItemNum = itemNum, .Hits = copy->Stat->Hits, .Copy = *std::move(copy)};

        if (UsesAmmo(masterID))
        {
            taken.Ammo = inventory.Lift(MasterComponentList[masterID].AmmoMasterId, 0);
        }

        mech.CalcBR();
        return taken;
    }
}

std::optional<MCMechBay::MCTaken> MCMechBay::TakeOut(MCLogMech& mech, const MCInventoryList::MCLifted& copy)
{
    return TakeOutAt(mech, copy.Item->MasterID, static_cast<uint8_t>(copy.Stat->ItemNum),
                     [&copy](const std::vector<std::shared_ptr<MCLogInventoryStat>>& stats)
                     { return std::ranges::find(stats, copy.Stat); });
}

std::optional<MCMechBay::MCTaken> MCMechBay::TakeOut(MCLogMech& mech, const MCLogInventoryItem& item, uint8_t itemNum)
{
    return TakeOutAt(mech, item.MasterID, itemNum,
                     [itemNum](const std::vector<std::shared_ptr<MCLogInventoryStat>>& stats)
                     { return std::ranges::find(stats, int32_t{itemNum}, &MCLogInventoryStat::ItemNum); });
}

MCMechBay::MCSpareRow MCMechBay::ToSpares(const MCTaken& taken, std::shared_ptr<MCLogInventoryItem>& spare)
{
    if (taken.Hits != 0)
    {
        return MCSpareRow::Thrown;
    }

    MCInventoryList& components = *GlobalLog()->ComponentInventory;
    spare = components.GetItemInfo(components.GetIndexFromMasterID(taken.MasterID));

    if (spare == nullptr)
    {
        spare = AddSpare(taken.MasterID);
    }

    if (spare->Count != 0)
    {
        ++spare->Count;
        return MCSpareRow::Counted;
    }

    spare->Count = 1;
    GlobalLog()->ReIndexInventory();
    return MCSpareRow::Listed;
}

void MCMechBay::PutBack(MCLogMech& mech, const MCTaken& taken)
{
    // Port-only: 1998 made the copy anew and added it as a part bought, behind the first of its kind or in front of it:
    // a drag let go of left a hit weapon in another's place, and in the other arm of the mission.
    mech.Inventory->PutBack(taken.Copy);

    if (taken.Ammo.has_value())
    {
        mech.Inventory->PutBack(*taken.Ammo);
    }

    const float tonnage = FittedTons(taken.MasterID);
    mech.UsedTonnage += tonnage;
    mech.WeaponTonnage += tonnage;
    mech.CalcBR();
}

void MCMechBay::OutOfDrop(MCLogMech& mech)
{
    if (mech.Deployed != 0)
    {
        GlobalLog()->UndeployMech(mech);
    }
}

std::shared_ptr<MCLogWarrior> MCMechBay::PilotOut(MCLogMech& mech)
{
    MCLogistics& logistics = *GlobalLog();
    std::shared_ptr<MCLogWarrior> pilot;
    logistics.AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, pilot);

    if (pilot == nullptr)
    {
        return nullptr;
    }

    if (mech.Deployed != 0)
    {
        logistics.UndeployMech(mech);
    }

    logistics.ShiftPilots(mech.PilotIndex, -1);
    pilot->Assigned = false;
    logistics.SetPilot(mech.SlotIndex, -1);
    logistics.ReorderWarriors();
    logistics.NumberPilots();
    mech.CalcBR();
    mech.CalcPilotModifier();
    return pilot;
}

bool MCMechBay::CanBoard(const MCLogMech& mech)
{
    return mech.LocalPart && GlobalLog()->ForceMechList->GetMechIndex(
                                 std::static_pointer_cast<const MCLogMech>(mech.shared_from_this())) >= 0;
}

void MCMechBay::Assign(MCLogWarrior& warrior)
{
    const MCLogistics& logistics = *GlobalLog();
    warrior.Assigned = true;
    logistics.ReorderWarriors();
    logistics.ShiftPilots(warrior.ListIndex, 1);
}

void MCMechBay::Unassign(MCLogWarrior& warrior)
{
    const MCLogistics& logistics = *GlobalLog();
    warrior.Assigned = false;
    logistics.ShiftPilots(warrior.ListIndex, -1);
    logistics.ReorderWarriors();
}

void MCMechBay::Board(MCLogWarrior& warrior, MCLogMech& mech, int32_t row)
{
    const MCLogistics& logistics = *GlobalLog();
    const int32_t pilotRow = warrior.ListIndex;
    logistics.SetPilot(row, pilotRow);
    // The repair block's battle rating paint worked it out (the row draws it each frame).
    mech.CalcBR();
    logistics.SetPilot(row, pilotRow);
    logistics.NumberPilots();
}

void MCMechBay::BoardOver(MCLogWarrior& warrior, MCLogMech& mech)
{
    if (mech.PilotIndex >= 0)
    {
        PilotOut(mech);
    }

    Assign(warrior);
    Board(warrior, mech, mech.SlotIndex);
}

void MCMechBay::MakeRoomInDrop(bool vehicle)
{
    for (auto& lance : GlobalLog()->DeploySlots)
    {
        for (auto& slot : lance)
        {
            int32_t& value = vehicle ? slot.Vehicle : slot.Unit;

            if (value > -1)
            {
                ++value;
            }
        }
    }
}

bool MCMechBay::ForceFull()
{
    const MCLogistics& logistics = *GlobalLog();
    return logistics.ForceMechList->GetMechCount() + logistics.ForceVehicleList->GetVehicleCount() > ForceUnits;
}

bool MCMechBay::JoinForce(MCLogMech& mech)
{
    // The original's pick-up assigns the mech; its drop on the force keeps it there unless the force is past its size.
    mech.Assigned = true;
    GlobalLog()->ReorderMechs();
    GlobalLog()->NumberMechs();

    if (ForceFull())
    {
        mech.Assigned = false;
        GlobalLog()->ReorderMechs();
        GlobalLog()->NumberMechs();
        return false;
    }

    MakeRoomInDrop(false);
    return true;
}

size_t MCMechBay::CrewSpares()
{
    MCLogistics& logistics = *GlobalLog();

    // Copies of the lists: a mech joining leaves the spares, a MechWarrior boarding leaves them too.
    for (const std::shared_ptr<MCLogMech>& mech : std::vector(logistics.MechList->Mechs))
    {
        if (!JoinForce(*mech))
        {
            break;
        }
    }

    logistics.NumberMechs();
    size_t boarded = 0;

    for (const std::shared_ptr<MCLogMech>& mech : std::vector(logistics.ForceMechList->Mechs))
    {
        if (mech->PilotIndex >= 0 || !CanBoard(*mech))
        {
            continue;
        }

        const std::vector<std::shared_ptr<MCLogWarrior>>& spares = logistics.WarriorList->Warriors;
        const auto fit = std::ranges::find_if(
            spares, [](const std::shared_ptr<MCLogWarrior>& warrior)
            { return warrior->WarriorStatus != MCLogWarrior::StatusKilled && warrior->Health > 0; });

        if (fit == spares.end())
        {
            break;
        }

        // The 'MECH BAY's boarding (MCLogisticsTabs::BoardPilot): assigned, then aboard.
        const std::shared_ptr<MCLogWarrior> warrior = *fit;
        Assign(*warrior);
        Board(*warrior, *mech, mech->SlotIndex);
        logistics.NumberPilots();
        boarded += mech->PilotIndex >= 0 ? 1 : 0;
    }

    return boarded;
}

bool MCMechBay::JoinForce(MCLogVehicle& vehicle)
{
    vehicle.Assigned = true;
    GlobalLog()->ReorderVehicles();
    GlobalLog()->NumberVehicles();

    if (ForceFull())
    {
        vehicle.Assigned = false;
        GlobalLog()->ReorderVehicles();
        GlobalLog()->NumberVehicles();
        return false;
    }

    MakeRoomInDrop(true);
    return true;
}

bool MCMechBay::LeaveForce(MCLogMech& mech)
{
    MCLogistics& logistics = *GlobalLog();
    const int32_t row = mech.SlotIndex;

    if (mech.Deployed != 0)
    {
        logistics.UndeployMech(mech);
    }

    const int32_t pilotIndex = mech.PilotIndex;
    const bool freed = pilotIndex >= 0;

    if (freed)
    {
        std::shared_ptr<MCLogWarrior> pilot;
        logistics.AssignedWarriorList->GetWarriorInfo(pilotIndex, pilot);
        pilot->Assigned = false;
        logistics.ShiftPilots(pilotIndex, -1);
        logistics.SetPilot(row, -1);
        logistics.ReorderWarriors();
        logistics.NumberPilots();
    }

    // Off the drop slots (the original took the mech's briefing block off the screen or the deploy pane; the pane is
    // listed again when the briefing screen shows).
    for (auto& lance : logistics.DeploySlots)
    {
        for (auto& slot : lance)
        {
            if (slot.Unit < 0)
            {
                continue;
            }

            if (slot.Unit == row)
            {
                slot.Unit = -1;
            }
            else if (row < slot.Unit)
            {
                slot.Unit = slot.Unit - 1;
            }
        }
    }

    mech.Deployed = false;
    mech.Assigned = false;
    logistics.ReorderMechs();
    logistics.NumberMechs();
    return freed;
}

void MCMechBay::LeaveForce(MCLogVehicle& vehicle)
{
    MCLogistics& logistics = *GlobalLog();
    logistics.RemoveVehicleFromSlots(vehicle.SlotIndex - logistics.ForceMechList->GetMechCount());
    vehicle.Deployed = false;
    vehicle.Assigned = false;
    logistics.ReorderVehicles();
    logistics.NumberVehicles();
}

std::shared_ptr<MCLogInventoryItem> MCMechBay::AddSpare(uint8_t masterID)
{
    return GlobalLog()->ComponentInventory->AddSpare(masterID);
}

void MCMechBay::AddSpares(uint8_t masterID, int32_t copies)
{
    const MCInventoryList& spares = *GlobalLog()->ComponentInventory;
    std::shared_ptr<MCLogInventoryItem> spare = spares.GetItemInfo(spares.GetIndexFromMasterID(masterID));

    if (spare == nullptr)
    {
        spare = AddSpare(masterID);
    }

    spare->Count += copies;
}
