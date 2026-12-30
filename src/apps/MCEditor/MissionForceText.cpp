#include "stdafx.h"
#include "MissionForceText.h"

#include "EditorText.h"
#include "resource.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
    constexpr UINT SHOP_START_TEXTS[SHOP_STARTS] = {IDS_SHOP_INNER_SPHERE, IDS_SHOP_CLAN, IDS_SHOP_NOTHING};

    CString numberText(int32_t number)
    {
        return std::format("{}", number).c_str();
    }

    ForSale forSaleOf(int32_t count)
    {
        if (count == MCShopCount::None)
        {
            return ForSale::None;
        }

        return count < 0 ? ForSale::NoLimit : ForSale::Number;
    }

    CString forSaleText(int32_t count)
    {
        switch (forSaleOf(count))
        {
            case ForSale::None:
                return resourceText(IDS_FOR_SALE_NONE);
            case ForSale::NoLimit:
                return resourceText(IDS_FOR_SALE_NO_LIMIT);
            default:
                return numberText(count);
        }
    }

    /// <summary>A line of the force, a unit's or another's.</summary>
    std::vector<CString> textsOf(const ForceEdit::Line& line, bool isUnit)
    {
        const CString equipment =
            isUnit ? resourceText(line.hasOwnEquipment ? IDS_EQUIPMENT_OWN : IDS_EQUIPMENT_STOCK) : CString();
        return {line.name.c_str(), numberText(line.number), equipment};
    }
}

CString forceKindText(ForceKind kind)
{
    switch (kind)
    {
        case ForceKind::Mech:
            return resourceText(IDS_KIND_MECH);
        case ForceKind::Vehicle:
            return resourceText(IDS_KIND_VEHICLE);
        case ForceKind::Pilot:
            return resourceText(IDS_KIND_PILOT);
        default:
            return resourceText(IDS_KIND_PART);
    }
}

std::vector<CString> forceLineTexts(const ForceEdit& force, size_t line)
{
    return textsOf(force.lines()[line], force.unitOf(line) != nullptr);
}

std::vector<std::vector<CString>> forceTexts(const ForceEdit& force)
{
    std::vector<std::vector<CString>> texts;

    for (const ForceEdit::Line& line : force.lines())
    {
        texts.push_back(textsOf(line, force.unitOf(texts.size()) != nullptr));
    }

    return texts;
}

CString forceUnitsText(const ForceEdit& force)
{
    CString units;
    units.Format(IDS_FORCE_UNITS, static_cast<int>(MCUnitsIn(force.force())), static_cast<int>(MCForceLimit::Owned));
    return units;
}

CString salvageText(const std::vector<MCNamedCount>& salvage)
{
    std::string text;

    for (const MCNamedCount& part : salvage)
    {
        text += std::format("{}{} {}", text.empty() ? "" : ", ", part.Count, part.Name);
    }

    return text.empty() ? resourceText(IDS_FOR_SALE_NONE) : CString(text.c_str());
}

CString salvageTitle(const std::string& type)
{
    CString title;
    title.Format(IDS_SALVAGE_OF_S, type.c_str());
    return title;
}

std::vector<CString> shopLineTexts(const ShopEdit::Line& line)
{
    return {line.name.c_str(), forceKindText(line.kind), forSaleText(line.forSale),
            line.forSale != line.starts ? forSaleText(line.starts) : CString()};
}

CString shopStartText(size_t start)
{
    return resourceText(SHOP_START_TEXTS[start]);
}

int32_t ShopChoice::countFor(ForSale made) const
{
    switch (made)
    {
        case ForSale::None:
            return MCShopCount::None;
        case ForSale::NoLimit:
            return MCShopCount::NoLimit;
        default:
            return number.value_or(1);
    }
}

ShopChoice shopChoiceOf(const ShopEdit& shop, const std::vector<size_t>& picked)
{
    if (picked.empty())
    {
        return {};
    }

    const std::vector<ShopEdit::Line>& lines = shop.lines();
    const int32_t first = lines[picked.front()].forSale;
    const bool areSame = std::ranges::all_of(picked, [&](size_t line) { return lines[line].forSale == first; });
    const bool arePilots =
        std::ranges::all_of(picked, [&](size_t line) { return lines[line].kind == ForceKind::Pilot; });
    return {.count = areSame ? std::optional(first) : std::nullopt,
            .choice = areSame ? std::optional(forSaleOf(first)) : std::nullopt,
            .canChoose = true,
            .canHaveNoLimit = !arePilots,
            .number = areSame && first > 0 ? std::optional(first) : std::nullopt,
            .most = arePilots ? 1 : MCForceLimit::Copies};
}

CString equipmentTitle(const std::string& type, size_t units)
{
    CString title;

    if (units > 1)
    {
        title.Format(IDS_EQUIPMENT_OF_UNITS, type.c_str(), static_cast<int>(units));
    }
    else
    {
        title.Format(IDS_EQUIPMENT_OF_S, type.c_str());
    }

    return title;
}

CString tonsText(double tons)
{
    constexpr double HUNDREDTHS = 100.0;
    return std::format("{}", std::round(tons * HUNDREDTHS) / HUNDREDTHS).c_str();
}

std::vector<CString> carriedPartTexts(const EquipmentEdit& equipment, const MCNamedCount& part)
{
    return {part.Name.c_str(), numberText(part.Count), tonsText(equipment.tonsOf(part.Name) * part.Count)};
}

CString tonsFreeText(const EquipmentEdit& equipment)
{
    CString tons;
    tons.Format(IDS_TONS_FREE, static_cast<LPCTSTR>(tonsText((std::max)(equipment.checked().FreeTons, 0.0))));
    return tons;
}

std::string equipmentMistake(const EquipmentEdit& equipment)
{
    const MCEquippedUnit& unit = equipment.checked();
    return unit.Mistakes.empty() ? std::string() : sentenceOf(unit.Mistakes.front().What);
}
