#include "mission/MCUnitEquipment.h"

#include "lib/MCFitText.h"
#include "mission/MCMissionSource.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <utility>

namespace
{
    using MCRefitRules::MCComponents;
    using MCRefitRules::MCFit;

    constexpr std::string_view MechProfile = "MechProfile";
    constexpr std::string_view VehicleProfile = "GroundVehicleProfile";
    constexpr std::string_view InventoryInfo = "InventoryInfo";
    constexpr std::string_view ItemBlock = "Item:";
    constexpr std::string_view MasterID = "MasterID";
    constexpr std::string_view FacesForward = "FacesForward";
    /// <summary>MCMasterComponent::Flags' bits for a part that fits vehicles, and for one of those that fits 'Mechs too.</summary>
    constexpr uint8_t FitsVehicles = 2;
    constexpr uint8_t FitsBoth = 1;
    /// <summary>The name index of a unit that is none of MCRefitRules::RestrictedMechs: a vehicle's are others' numbers.</summary>
    constexpr int32_t NoMechIndex = -1;

    /// <summary>A name to compare: in lower case, its runs of blanks one space ("C Pulse  Laser" has two).</summary>
    std::string Plain(std::string_view name)
    {
        std::string plain;

        for (const char letter : name)
        {
            const bool blank = std::isspace(static_cast<unsigned char>(letter)) != 0;

            if (!blank)
            {
                plain += static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
            }
            else if (!plain.empty() && !plain.ends_with(' '))
            {
                plain += ' ';
            }
        }

        plain.erase(plain.find_last_not_of(' ') + 1);
        return plain;
    }

    /// <summary>Whether a map maker can fit, give or sell a part of <paramref name="form"/>, as the refit and the shop.</summary>
    bool CanBeFitted(MCComponentForm form)
    {
        return MCRefitRules::IsWeapon(form) || MCRefitRules::IsEquipment(form);
    }

    /// <summary>A number of tons as a sentence has it: 9.5, 30.25, 4.</summary>
    std::string Tons(double tons)
    {
        constexpr double Hundredths = 100.0;
        const double rounded = std::round(tons * Hundredths) / Hundredths;
        return std::format("{} ton{}", rounded, rounded == 1.0 ? "" : "s");
    }

    struct MCFittedWeapon
    {
        uint8_t MasterID = 0;
        /// <summary>The file's FacesForward.</summary>
        int32_t Facing = 1;

        auto operator<=>(const MCFittedWeapon&) const = default;
    };

    /// <summary>A unit's items as its profile has them, in its order.</summary>
    struct MCItems
    {
        /// <summary>What isn't a weapon or ammunition: its engine and actuators, and its sensor, ECM and probe.</summary>
        std::vector<uint8_t> Others;
        std::vector<MCFittedWeapon> Weapons;
        std::vector<uint8_t> Ammo;

        bool operator==(const MCItems&) const = default;
    };

    std::string ItemName(size_t item)
    {
        return std::format("{}{}", ItemBlock, item);
    }

    /// <summary>The items of <paramref name="fit"/>; none when one doesn't read, or is no part of the game's.</summary>
    std::optional<MCItems> ItemsOf(const MCFitText& fit, MCComponents components)
    {
        MCItems items;
        size_t item = 0;

        const auto each = [&](std::string_view count, auto&& add)
        {
            constexpr double Most = UINT8_MAX;
            const std::optional<double> number = fit.Number(InventoryInfo, count);

            if (!number.has_value() || *number < 0 || *number > Most)
            {
                return false;
            }

            for (auto left = static_cast<int32_t>(*number); left > 0; left--, item++)
            {
                const std::string block = ItemName(item);
                const double id = fit.Number(block, MasterID).value_or(-1.0);

                if (id < 0 || id >= static_cast<double>(components.size()) ||
                    components[static_cast<size_t>(id)].MasterID < 0)
                {
                    return false;
                }

                add(static_cast<uint8_t>(id), block);
            }

            return true;
        };

        const bool read = each("NumOther", [&](uint8_t id, const std::string&) { items.Others.push_back(id); }) &&
                          each("NumWeapons",
                               [&](uint8_t id, const std::string& block)
                               {
                                   const bool faces = fit.Number(block, FacesForward).value_or(1.0) != 0.0;
                                   items.Weapons.push_back({.MasterID = id, .Facing = faces ? 1 : 0});
                               }) &&
                          each("NumAmmo", [&](uint8_t id, const std::string&) { items.Ammo.push_back(id); });
        return read ? std::optional(std::move(items)) : std::nullopt;
    }

    /// <summary>The items of a profile in the parts' order, to compare; none when they don't read.</summary>
    std::optional<MCItems> SortedItemsOf(std::string_view profile, MCComponents components)
    {
        std::optional<MCItems> items = ItemsOf(MCFitText(profile), components);

        if (items.has_value())
        {
            std::ranges::sort(items->Others);
            std::ranges::sort(items->Weapons);
            std::ranges::sort(items->Ammo);
        }

        return items;
    }

    /// <summary>Writes how many items a profile has, and for a 'Mech which are in its critical slots.</summary>
    void SetItems(MCFitText& fit, const MCItems& items, const MCRefitRules::MCItemSlots& slots, bool isMech)
    {
        fit.Set(InventoryInfo, "uc", "NumOther", std::to_string(items.Others.size()));
        fit.Set(InventoryInfo, "uc", "NumWeapons", std::to_string(items.Weapons.size()));
        fit.Set(InventoryInfo, "uc", "NumAmmo", std::to_string(items.Ammo.size()));

        for (size_t location = 0; isMech && location < slots.size(); location++)
        {
            for (size_t slot = 0; slot < static_cast<size_t>(NumLocationCriticalSpaces[location]); slot++)
            {
                const MCRefitRules::MCItemSlot& entry = slots[location][slot];
                fit.Set(MechLocationNames[location], "uc[2]", std::format("Component:{}", slot),
                        std::format("{},{}", entry.Row, entry.Column));
            }
        }

        fit.RemoveBlocks([](std::string_view block) { return block.starts_with(ItemBlock); });
    }

    /// <summary>What a profile says of its unit but for its items: the same for a variant's and one made of it.</summary>
    std::string WithoutItems(std::string_view profile)
    {
        MCFitText fit(profile);
        MCRefitRules::MCItemSlots slots{};
        MCRefitRules::EmptySlots(slots);
        SetItems(fit, {}, slots, fit.Value("Header", "FileType") == MechProfile);
        std::string text = fit.Text();
        std::erase(text, '\r');
        return text;
    }

    /// <summary>A named part and how many of it a unit is to have.</summary>
    struct MCWanted
    {
        uint8_t MasterID = 0;
        int32_t Count = 0;
        std::string Name;
    };

    /// <summary>A unit whose equipment changes: <see cref="MCEquipUnit"/>.</summary>
    class MCRefit
    {
    public:
        MCRefit(std::string_view profile, MCComponents components) : _fit(profile), _components(components) {}

        MCEquippedUnit Run(std::span<const MCNamedCount> equipment)
        {
            const std::string type = _fit.Value("Header", "FileType").value_or("");
            _isMech = type == MechProfile;
            std::optional<MCItems> items = ItemsOf(_fit, _components);

            if ((!_isMech && type != VehicleProfile) || !items.has_value())
            {
                Mistake("", "a unit of this type can't have equipment of its own");
                return std::move(_unit);
            }

            _items = std::move(*items);
            ReadList(equipment);

            if (!_unit.Mistakes.empty())
            {
                return std::move(_unit);
            }

            TakeOut();
            Weigh();
            PutIn();

            if (_unit.Mistakes.empty() && _isChanged)
            {
                Write();
            }

            return std::move(_unit);
        }

    private:
        void Mistake(std::string_view part, std::string what)
        {
            _unit.Mistakes.push_back({.Part = std::string(part), .What = std::move(what)});
        }

        const MCMasterComponent& Part(uint8_t masterID) const { return _components[masterID]; }

        /// <summary>Finds the parts the list names, each once.</summary>
        void ReadList(std::span<const MCNamedCount> equipment)
        {
            for (const MCNamedCount& line : equipment)
            {
                const std::expected<uint8_t, std::string> id = MCPartNamed(_components, line.Name);

                if (!id.has_value())
                {
                    Mistake(line.Name, id.error());
                }
                else if (std::ranges::contains(_wanted, *id, &MCWanted::MasterID))
                {
                    Mistake(line.Name, std::format("\"{}\" is given twice", line.Name));
                }
                else
                {
                    _wanted.push_back({.MasterID = *id, .Count = line.Count, .Name = line.Name});
                }
            }
        }

        int32_t Wanted(uint8_t masterID) const
        {
            const auto found = std::ranges::find(_wanted, masterID, &MCWanted::MasterID);
            return found != _wanted.end() ? found->Count : 0;
        }

        int32_t Fitted(uint8_t masterID) const
        {
            return static_cast<int32_t>(std::ranges::count(_items.Others, masterID) +
                                        std::ranges::count(_items.Weapons, masterID, &MCFittedWeapon::MasterID));
        }

        /// <summary>Takes out the weapons the list hasn't, each with its ammunition, and a sensor, ECM or probe it replaces.</summary>
        void TakeOut()
        {
            std::array<int32_t, MaxMasterComponentRows> kept{};

            const size_t taken = std::erase_if(_items.Weapons,
                                               [&](const MCFittedWeapon& weapon)
                                               {
                                                   if (kept[weapon.MasterID] < Wanted(weapon.MasterID))
                                                   {
                                                       kept[weapon.MasterID]++;
                                                       return false;
                                                   }

                                                   TakeAmmo(weapon.MasterID);
                                                   return true;
                                               });
            const size_t swapped = std::erase_if(
                _items.Others,
                [&](uint8_t masterID)
                {
                    const MCComponentForm form = Part(masterID).Form;
                    return MCRefitRules::IsEquipment(form) && Wanted(masterID) == 0 &&
                           std::ranges::any_of(_wanted,
                                               [&](const MCWanted& wanted)
                                               {
                                                   return Part(wanted.MasterID).Form == form &&
                                                          (wanted.Count > 0 || wanted.MasterID == masterID);
                                               });
                });
            _isChanged = taken + swapped > 0;
        }

        void TakeAmmo(uint8_t weapon)
        {
            if (!MCRefitRules::UsesAmmo(Part(weapon).Form))
            {
                return;
            }

            if (const auto ammo = std::ranges::find(_items.Ammo, Part(weapon).AmmoMasterId); ammo != _items.Ammo.end())
            {
                _items.Ammo.erase(ammo);
            }
        }

        /// <summary>The tons free and the kinds of parts it has, as the 'MECH BAY counts them.</summary>
        void Weigh()
        {
            const auto tonsOf = [this](std::string_view block, std::string_view name)
            { return static_cast<float>(_fit.Number(block, name).value_or(0.0)); };
            const float tonnage = tonsOf("General", "CurTonnage");
            float used = MCRefitRules::FrameTons(tonnage, tonsOf("Armor", "Tonnage"), tonsOf("Engine", "Tonnage"));

            const auto add = [&](uint8_t masterID)
            {
                const MCMasterComponent& part = Part(masterID);
                used += part.Tonnage;
                _mech.Forms |= MCRefitRules::FormBit(part.Form);
                _payload += MCRefitRules::InPayload(part.Form) ? static_cast<double>(part.Tonnage) : 0.0;
            };

            std::ranges::for_each(_items.Others, add);
            std::ranges::for_each(_items.Weapons, add, &MCFittedWeapon::MasterID);
            std::ranges::for_each(_items.Ammo, add);
            const double index = _isMech ? _fit.Number("General", "NameIndex").value_or(NoMechIndex) : NoMechIndex;
            // The file may be anyone's: a number past an int32_t is no 'Mech's.
            _mech.NameIndex = index >= 0.0 && index <= INT32_MAX ? static_cast<int32_t>(index) : NoMechIndex;
            _mech.FreeTons = static_cast<double>(tonnage) - static_cast<double>(used);
        }

        /// <summary>Puts in what the list has and the unit hasn't, noting what the refit wouldn't.</summary>
        void PutIn()
        {
            bool isOver = false;

            for (const MCWanted& wanted : _wanted)
            {
                const MCMasterComponent& part = Part(wanted.MasterID);
                const float tons = MCRefitRules::FittedTons(_components, wanted.MasterID);

                for (int32_t copies = wanted.Count - Fitted(wanted.MasterID); copies > 0; copies--)
                {
                    MCFit fit = MCRefitRules::WhyNotFit(part, tons, _mech);

                    if (fit == MCFit::TooHeavy)
                    {
                        // The whole list's mistake; there may be another about the part itself.
                        isOver = true;
                        MCRefitRules::MCRefitMech roomy = _mech;
                        roomy.FreeTons = tons;
                        fit = MCRefitRules::WhyNotFit(part, tons, roomy);
                    }

                    if (const std::string why = WhyNot(part, fit); !why.empty())
                    {
                        Mistake(wanted.Name, why);
                        break;
                    }

                    _mech.FreeTons -= static_cast<double>(tons);
                    _mech.Forms |= MCRefitRules::FormBit(part.Form);
                    _payload += static_cast<double>(tons);
                    _isChanged = true;
                    Add(wanted.MasterID);
                }
            }

            _unit.FreeTons = _mech.FreeTons;

            if (isOver && _unit.Mistakes.empty())
            {
                Mistake("", std::format("{} too heavy: it can carry {} of weapons and sensors, and has {}",
                                        Tons(-_mech.FreeTons), Tons(_payload + _mech.FreeTons), Tons(_payload)));
            }

            if (std::ssize(_items.Weapons) > MCForceLimit::Weapons)
            {
                Mistake("", std::format("it has {} weapons, and may have {}", _items.Weapons.size(),
                                        MCForceLimit::Weapons));
            }
        }

        /// <summary>Why a part doesn't fit, but for its weight; empty when it does.</summary>
        std::string WhyNot(const MCMasterComponent& part, MCFit fit) const
        {
            const std::string name = MCPartName(part);

            if (!_isMech && (part.Flags & FitsVehicles) == 0)
            {
                return std::format("a vehicle can't have a \"{}\"", name);
            }

            if (_isMech && (part.Flags & (FitsVehicles | FitsBoth)) == FitsVehicles)
            {
                return std::format("a 'Mech can't have a \"{}\"", name);
            }

            switch (fit)
            {
                case MCFit::OneFitted:
                    return std::format("it can have one {}, and has one already",
                                       part.Form == MCComponentForm::Ecm     ? "ECM"
                                       : part.Form == MCComponentForm::Probe ? "probe"
                                                                             : "sensor");
                case MCFit::NotThisMech:
                    return std::format("only {} can have a \"{}\"", MCRefitRules::RestrictedMechNames, name);
                default:
                    return {};
            }
        }

        void Add(uint8_t masterID)
        {
            const MCMasterComponent& part = Part(masterID);

            if (!MCRefitRules::IsWeapon(part.Form))
            {
                _items.Others.push_back(masterID);
                return;
            }

            _items.Weapons.push_back({.MasterID = masterID});

            if (MCRefitRules::UsesAmmo(part.Form))
            {
                _items.Ammo.push_back(part.AmmoMasterId);
            }
        }

        /// <summary>
        /// Writes the profile: its variant's, with the new items and, for a 'Mech, their critical slots, placed as the game
        /// places a refitted one's when a mission starts (LogisticsMechProfileWriter): the other items, the weapons, then
        /// the ammunition.
        /// </summary>
        void Write()
        {
            MCRefitRules::MCItemSlots slots{};
            MCRefitRules::EmptySlots(slots);
            std::string blocks;
            size_t item = 0;

            const auto add = [&](uint8_t masterID, std::string_view more)
            {
                const std::optional<int32_t> location =
                    MCRefitRules::PlaceItem(slots, _components, masterID, static_cast<int32_t>(item), 0);
                blocks += std::format("[{}]\nuc {} = {}\n{}\n", ItemName(item++), MasterID, masterID, more);
                return location;
            };

            std::ranges::for_each(_items.Others, [&](uint8_t masterID) { add(masterID, ""); });

            for (const MCFittedWeapon& weapon : _items.Weapons)
            {
                const auto location = add(weapon.MasterID, std::format("uc {} = {}\n", FacesForward, weapon.Facing));

                // Without a slot its shots would have nowhere to come from (OB-182).
                if (_isMech && !location.has_value())
                {
                    Mistake("", "its arms and side torsos have no room for all its weapons");
                    return;
                }
            }

            std::ranges::for_each(_items.Ammo, [&](uint8_t masterID) { add(masterID, "l Amount = -1\n"); });
            SetItems(_fit, _items, slots, _isMech);
            _fit.Add(blocks);
            _unit.Profile = _fit.Text();
        }

        MCFitText _fit;
        MCComponents _components;
        bool _isMech = false;
        /// <summary>Whether it has something its variant hasn't, or the other way round.</summary>
        bool _isChanged = false;
        MCItems _items;
        std::vector<MCWanted> _wanted;
        MCRefitRules::MCRefitMech _mech;
        /// <summary>The tons of its weapons, ammunition and sensors.</summary>
        double _payload = 0.0;
        MCEquippedUnit _unit;
    };
}

bool MCIsSameName(std::string_view a, std::string_view b)
{
    return Plain(a) == Plain(b);
}

std::string MCPartName(const MCMasterComponent& part)
{
    std::string shown = part.Name;
    const auto twice = std::ranges::unique(shown, [](char a, char b) { return a == ' ' && b == ' '; });
    shown.erase(twice.begin(), twice.end());
    return shown;
}

std::expected<uint8_t, std::string> MCPartNamed(MCComponents components, std::string_view name)
{
    // What a map maker may ask for that a unit's variant settles, as the words in the parts' names.
    constexpr std::array<std::string_view, 5> OfVariant = {"armor", "armour", "engine", "heat sink", "jump jet"};
    const std::string typed = Plain(name);

    for (const MCMasterComponent& component : components)
    {
        if (component.MasterID < 0)
        {
            continue;
        }

        const bool isNamed = Plain(component.Name) == typed;

        if (CanBeFitted(component.Form))
        {
            if (isNamed)
            {
                return static_cast<uint8_t>(component.MasterID);
            }
        }
        else if (isNamed && component.Form == MCComponentForm::Ammo)
        {
            return std::unexpected(std::format("\"{}\" comes with its weapon: leave it out", name));
        }
    }

    if (std::ranges::any_of(OfVariant, [&typed](std::string_view word) { return typed.contains(word); }))
    {
        return std::unexpected(std::format(
            "\"{}\" can't be changed: a unit's armor, engine, heat sinks and jump jets are its variant's", name));
    }

    const std::vector<std::string> names = MCPartNames(components);
    const std::optional<std::string_view> nearest = MCNearestWord(name, {names.begin(), names.end()});
    return std::unexpected(std::format("there is no weapon or sensor \"{}\"{}", name,
                                       nearest.has_value() ? std::format("; did you mean \"{}\"?", *nearest) : ""));
}

std::vector<std::string> MCPartNames(MCComponents components)
{
    std::vector<std::string> names;

    for (const MCMasterComponent& component : components)
    {
        if (component.MasterID >= 0 && CanBeFitted(component.Form))
        {
            names.push_back(MCPartName(component));
        }
    }

    return names;
}

MCEquippedUnit MCEquipUnit(std::string_view profile, std::span<const MCNamedCount> equipment, MCComponents components)
{
    return MCRefit(profile, components).Run(equipment);
}

std::vector<MCNamedCount> MCEquipmentOf(std::string_view profile, MCComponents components)
{
    std::vector<MCNamedCount> equipment;
    const std::optional<MCItems> items = ItemsOf(MCFitText(profile), components);

    if (!items.has_value())
    {
        return equipment;
    }

    const auto add = [&](uint8_t masterID)
    {
        const std::string name = MCPartName(components[masterID]);

        if (const auto found = std::ranges::find(equipment, name, &MCNamedCount::Name); found != equipment.end())
        {
            found->Count++;
        }
        else if (CanBeFitted(components[masterID].Form))
        {
            equipment.push_back({.Name = name, .Count = 1});
        }
    };

    std::ranges::for_each(items->Weapons, add, &MCFittedWeapon::MasterID);
    std::ranges::for_each(items->Others, add);
    return equipment;
}

std::optional<std::vector<MCNamedCount>> MCEquipmentFrom(std::string_view profile, std::string_view equipped,
                                                         MCComponents components)
{
    if (WithoutItems(profile) != WithoutItems(equipped))
    {
        return std::nullopt;
    }

    std::vector<MCNamedCount> equipment = MCEquipmentOf(equipped, components);

    // A sensor, ECM or probe is said only where it isn't the variant's: another in its place, or 0 for none.
    for (const MCNamedCount& has : MCEquipmentOf(profile, components))
    {
        const std::expected<uint8_t, std::string> id = MCPartNamed(components, has.Name);

        if (!id.has_value() || !MCRefitRules::IsEquipment(components[*id].Form))
        {
            continue;
        }

        const auto isOfForm = [&](const MCNamedCount& part)
        {
            const std::expected<uint8_t, std::string> other = MCPartNamed(components, part.Name);
            return other.has_value() && components[*other].Form == components[*id].Form;
        };

        if (std::erase(equipment, has) == 0 && std::ranges::none_of(equipment, isOfForm))
        {
            equipment.push_back({.Name = has.Name, .Count = 0});
        }
    }

    const MCEquippedUnit made = MCEquipUnit(profile, equipment, components);
    const std::optional<MCItems> items = SortedItemsOf(equipped, components);
    const bool isMade = made.Mistakes.empty() && items.has_value() &&
                        SortedItemsOf(made.Profile.value_or(std::string(profile)), components) == items;
    return isMade ? std::optional(std::move(equipment)) : std::nullopt;
}
