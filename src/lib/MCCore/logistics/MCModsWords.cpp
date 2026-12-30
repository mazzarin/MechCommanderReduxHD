// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH).

#include "logistics/MCModsWords.h"

#include "logistics/MCMapPackage.h"
#include "lib/MCFitText.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <iterator>
#include <optional>
#include <set>
#include <string_view>
#include <utility>

using MCMapPackage::Lowered;

namespace
{
    constexpr std::string_view StartFolder = "data/savegame/";
    constexpr std::string_view ProfileFolder = "data/missions/profiles/";
    constexpr std::string_view WarriorFolder = "data/missions/warriors/";
    constexpr std::string_view VehiclePrefix = "pv";
    constexpr std::string_view General = "General";
    /// <summary>Things a page shows value by value; of more, it counts them.</summary>
    constexpr size_t MostShown = 12;
    /// <summary>Names a sentence gives; of more, how many.</summary>
    constexpr size_t MostNamed = 3;

    struct MCLabel
    {
        /// <summary>The value's name in the data: a part's column, or a unit's block and entry.</summary>
        std::string_view Name;
        std::string_view Shown;
        /// <summary>For many things at once: "48 with other damage".</summary>
        std::string_view Many;
    };

    constexpr std::array<MCLabel, 13> PartLabels = {{{"damage", "Damage", "damage"},
                                                     {"recharge", "Recharge", "recharge"},
                                                     {"heat", "Heat", "heat"},
                                                     {"missiles", "Missiles", "missiles"},
                                                     {"weight", "Weight", "weight"},
                                                     {"price", "Price", "price"},
                                                     {"shortest range", "Shortest range", "range"},
                                                     {"short range", "Short range", "range"},
                                                     {"medium range", "Medium range", "range"},
                                                     {"long range", "Long range", "range"},
                                                     {"range", "Range", "range"},
                                                     {"strength", "Strength", "strength"},
                                                     {"shots a ton", "Shots per ton", "shots"}}};

    constexpr std::string_view LeftArmor = "Left armor";
    constexpr std::string_view RightArmor = "Right armor";
    constexpr std::string_view SideArmor = "Side armor";

    constexpr std::array<MCLabel, 12> UnitLabels = {{{"general.name", "Name", "names"},
                                                     {"engine.maxrunspeed", "Speed", "speed"},
                                                     {"engine.maxmovespeed", "Speed", "speed"},
                                                     {"engine.jumprange", "Jump range", "jump range"},
                                                     {"general.curtonnage", "Weight", "weight"},
                                                     {"general.resourcepoints", "Price", "price"},
                                                     {"maxarmorpoints", "Armor", "armor"},
                                                     {"front.maxarmorpoints", "Front armor", "armor"},
                                                     {"left.maxarmorpoints", LeftArmor, "armor"},
                                                     {"right.maxarmorpoints", RightArmor, "armor"},
                                                     {"rear.maxarmorpoints", "Rear armor", "armor"},
                                                     {"turret.maxarmorpoints", "Turret armor", "armor"}}};

    std::string TextOf(const std::optional<std::vector<uint8_t>>& bytes)
    {
        return bytes.has_value() ? std::string(bytes->begin(), bytes->end()) : std::string();
    }

    std::string_view TrimmedOf(std::string_view text)
    {
        constexpr std::string_view Blanks = " \t\r\n\"";
        const size_t from = text.find_first_not_of(Blanks);
        return from == std::string_view::npos ? std::string_view()
                                              : text.substr(from, text.find_last_not_of(Blanks) - from + 1);
    }

    /// <summary>1998's letters as UTF-8.</summary>
    std::string InUtf8(std::string_view text)
    {
        std::string utf8;

        for (const char letter : text)
        {
            const auto code = static_cast<uint8_t>(letter);

            if (code < 0x80)
            {
                utf8 += letter;
            }
            else
            {
                utf8 += static_cast<char>(0xC0 | (code >> 6));
                utf8 += static_cast<char>(0x80 | (code & 0x3F));
            }
        }

        return utf8;
    }

    /// <summary>A value as a page shows it: "0.5", "5,000", a name without its quotes.</summary>
    std::string ShownValue(std::string_view value)
    {
        const std::string_view text = TrimmedOf(value);
        const bool isNumber =
            !text.empty() &&
            std::ranges::all_of(text, [](char c) { return std::string_view("-.0123456789").contains(c); });

        if (!isNumber)
        {
            return InUtf8(text);
        }

        const bool isNegative = text.starts_with('-');
        const std::string_view digits = isNegative ? text.substr(1) : text;
        std::string whole(digits.substr(0, digits.find('.')));
        std::string rest(digits.contains('.') ? digits.substr(digits.find('.') + 1) : std::string_view());
        whole.erase(0, (std::min)(whole.find_first_not_of('0'), whole.size()));
        rest.erase(rest.find_last_not_of('0') + 1);
        whole = whole.empty() ? "0" : whole;

        for (size_t at = whole.size(); at > 3; at -= 3)
        {
            whole.insert(at - 3, ",");
        }

        return std::format("{}{}{}{}", isNegative && (whole != "0" || !rest.empty()) ? "-" : "", whole,
                           rest.empty() ? "" : ".", rest);
    }

    std::string Counted(size_t count, std::string_view one, std::string_view many)
    {
        return std::format("{} {}", count, count == 1 ? one : many);
    }

    /// <summary>Whether a part's row is a weapon's: its form (the fourth field) has a damage column.</summary>
    bool HasDamage(const std::vector<std::string>& fields)
    {
        constexpr size_t FormField = 3;
        return fields.size() > FormField &&
               std::ranges::contains(MCModParts::ColumnsOf(fields[FormField]), "damage", &MCModParts::MCColumn::Name);
    }

    std::string Listed(std::span<const std::string> things)
    {
        std::string listed;

        for (size_t i = 0; i < things.size(); i++)
        {
            listed += i == 0 ? "" : i + 1 == things.size() ? " and " : ", ";
            listed += things[i];
        }

        return listed;
    }

    const MCLabel* LabelOf(std::span<const MCLabel> labels, std::string_view name)
    {
        const auto found = std::ranges::find(labels, name, &MCLabel::Name);
        return found == labels.end() ? nullptr : &*found;
    }

    std::string_view FileOf(std::string_view path)
    {
        const std::string_view name = path.substr(path.rfind('/') + 1);
        return name.substr(0, name.rfind('.'));
    }

    struct MCValue
    {
        std::string What;
        std::string Many;
        std::string Was;
        std::string Now;
    };

    /// <summary>A part's or a unit's changed values.</summary>
    struct MCThingChanged
    {
        std::string Key;
        std::string Name;
        std::vector<MCValue> Values;
        /// <summary>Whether something of it changed that a page only counts.</summary>
        bool Other = false;
    };

    MCThingChanged& ThingOf(std::vector<MCThingChanged>& things, const std::string& key, const std::string& name)
    {
        const auto found = std::ranges::find(things, key, &MCThingChanged::Key);
        return found != things.end() ? *found : things.emplace_back(MCThingChanged{.Key = key, .Name = name});
    }

    /// <summary>What the shops sell of one kind: what's new there, and what's gone.</summary>
    struct MCShopChange
    {
        std::set<std::string> Added;
        std::set<std::string> Gone;
        std::set<std::string> Changed;
    };
}

struct MCModsWords::MCSorted
{
    std::vector<MCThingChanged> Weapons;
    std::vector<MCThingChanged> Parts;
    std::vector<MCThingChanged> Mechs;
    std::vector<MCThingChanged> Vehicles;
    std::vector<std::string> NewWeapons;
    std::vector<std::string> NewParts;
    std::set<std::string> NewMechs;
    std::set<std::string> NewVehicles;
    MCShopChange SoldParts;
    MCShopChange SoldMechs;
    MCShopChange SoldVehicles;
    bool IsShop = false;
    std::optional<std::pair<std::string, std::string>> Points;
    bool Spares = false;
    /// <summary>The list of every part there is (allcomp.fit).</summary>
    bool Catalogue = false;
    std::set<std::string> PartPictures;
    /// <summary>Parts at another place among the shop's.</summary>
    std::set<std::string> Placed;
    bool Company = false;
    size_t PartNames = 0;
    std::set<std::string> Crews;
    std::set<std::string> Texts;
    size_t Pictures = 0;
    size_t Sounds = 0;
    size_t Movies = 0;
    size_t Scripts = 0;
    size_t Missions = 0;
    size_t OtherFiles = 0;
};

MCModsWords::MCModsWords(const MCModBase& base) : _Base(base), _Parts(TextOf(base.Read(MCModParts::Path)))
{
}

std::string MCModsWords::PartOf(const std::string& part, std::span<const MCModRead> mods) const
{
    size_t number = 0;
    std::from_chars(part.data(), part.data() + part.size(), number);

    if (std::string name = number < _Parts.Count() ? _Parts.NameOf(number) : std::string(); !name.empty())
    {
        return InUtf8(name);
    }

    for (const MCModRead& mod : mods)
    {
        for (const MCModChange& change : mod.Changes)
        {
            if (change.Kind == MCModKind::Part && change.Item == part && change.Now.has_value())
            {
                const std::vector<std::string> fields = MCModParts::FieldsOf(*change.Now);
                return fields.size() > 1 ? InUtf8(fields[1]) : std::format("Part {}", part);
            }
        }
    }

    return std::format("Part {}", part);
}

std::string MCModsWords::UnitOf(const std::string& path) const
{
    // Asked for each value changed: read once.
    std::string& known = _UnitNames[path];

    if (!known.empty())
    {
        return known;
    }

    const MCFitText unit(TextOf(_Base.Read(path)));
    const std::optional<std::string> name =
        unit.Value(General, "MechType").has_value() ? unit.Value(General, "MechType") : unit.Value(General, "Name");
    known = name.has_value() ? InUtf8(*name) : std::string(FileOf(path));
    return known;
}

bool MCModsWords::IsWeapon(const std::string& part) const
{
    size_t number = 0;
    std::from_chars(part.data(), part.data() + part.size(), number);
    return HasDamage(_Parts.Fields(number));
}

auto MCModsWords::Sorted(const MCModRead& mod) const -> MCSorted
{
    MCSorted sorted;
    std::set<std::string> names;

    const auto addPartValue = [&](const MCModChange& change)
    {
        MCThingChanged& thing = ThingOf(IsWeapon(change.Item) ? sorted.Weapons : sorted.Parts, change.Item,
                                        PartOf(change.Item, std::span(&mod, 1)));

        if (const MCLabel* label = LabelOf(PartLabels, change.Name); label != nullptr)
        {
            thing.Values.push_back({std::string(label->Shown), std::string(label->Many),
                                    ShownValue(change.Was.value_or("")), ShownValue(change.Now.value_or(""))});
        }
        else
        {
            thing.Other = true;
        }
    };

    const auto addUnitValue = [&](const MCModChange& change)
    {
        const bool isVehicle = FileOf(change.Path).starts_with(VehiclePrefix);
        MCThingChanged& thing = ThingOf(isVehicle ? sorted.Vehicles : sorted.Mechs, change.Path, UnitOf(change.Path));
        const std::string block = Lowered(change.Item);
        const MCLabel* label =
            change.Kind == MCModKind::Entry
                ? LabelOf(UnitLabels,
                          block == "maxarmorpoints" ? block : std::format("{}.{}", block, Lowered(change.Name)))
                : nullptr;

        if (label == nullptr)
        {
            thing.Other = true;
            return;
        }

        MCValue value{std::string(label->Shown), std::string(label->Many), ShownValue(change.Was.value_or("")),
                      ShownValue(change.Now.value_or(""))};
        const auto same = std::ranges::find(thing.Values, value.What, &MCValue::What);

        // A 'Mech's armor is one: all its places' together, below.
        if (same == thing.Values.end())
        {
            thing.Values.push_back(std::move(value));
        }
    };

    const auto addSold = [&](const MCModChange& change)
    {
        sorted.IsShop = true;
        const size_t colon = change.Item.find(':');
        const std::string kind = change.Item.substr(0, colon);
        const std::string item = colon == std::string::npos ? std::string() : change.Item.substr(colon + 1);
        MCShopChange* const of = kind == "Mech"        ? &sorted.SoldMechs
                                 : kind == "Vehicle"   ? &sorted.SoldVehicles
                                 : kind == "Componant" ? &sorted.SoldParts
                                                       : nullptr;

        if (of != nullptr)
        {
            (!change.Now.has_value()   ? of->Gone
             : !change.Was.has_value() ? of->Added
                                       : of->Changed)
                .insert(item.substr(0, item.find('#')));
        }
    };

    for (const MCModChange& change : mod.Changes)
    {
        const bool isUnit = change.Path.starts_with(ProfileFolder);

        switch (change.Kind)
        {
            case MCModKind::PartValue:
            {
                if (change.Name == "name" || change.Name == "short name")
                {
                    names.insert(change.Item);
                }
                else
                {
                    addPartValue(change);
                }

                break;
            }
            case MCModKind::Part:
            {
                const bool isWeapon = HasDamage(MCModParts::FieldsOf(change.Now.value_or("")));
                std::string name = PartOf(change.Item, std::span(&mod, 1));

                if (change.Was.has_value() && _Parts.IsUsed(static_cast<size_t>(std::atoi(change.Item.c_str()))))
                {
                    ThingOf(isWeapon ? sorted.Weapons : sorted.Parts, change.Item, name).Other = true;
                }
                else
                {
                    (isWeapon ? sorted.NewWeapons : sorted.NewParts).push_back(std::move(name));
                }

                break;
            }
            case MCModKind::Entry:
            case MCModKind::Equipment:
            {
                if (isUnit)
                {
                    addUnitValue(change);
                }
                else if (change.Path.starts_with(WarriorFolder))
                {
                    sorted.Crews.insert(change.Path);
                }
                else
                {
                    sorted.Texts.insert(std::format("{} {}", change.Path, change.Item));
                }

                break;
            }
            case MCModKind::Sold:
                addSold(change);
                break;
            case MCModKind::Stock:
                (change.Path.starts_with(StartFolder) ? sorted.Spares : sorted.Catalogue) = true;
                break;
            case MCModKind::Points:
                sorted.Points = sorted.Points.has_value()
                                    ? sorted.Points
                                    : std::optional(std::pair(ShownValue(change.Was.value_or("0")),
                                                              ShownValue(change.Now.value_or("0"))));
                break;
            case MCModKind::Company:
                sorted.Company = true;
                break;
            case MCModKind::Order:
                sorted.Placed.insert(change.Item);
                break;
            case MCModKind::Picture:
                sorted.PartPictures.insert(change.Item);
                break;
            case MCModKind::File:
            {
                const std::string_view path = change.Path;

                if (isUnit)
                {
                    const bool isVehicle = FileOf(path).starts_with(VehiclePrefix);

                    if (_Base.Has(path))
                    {
                        ThingOf(isVehicle ? sorted.Vehicles : sorted.Mechs, change.Path, UnitOf(change.Path)).Other =
                            true;
                    }
                    else
                    {
                        (isVehicle ? sorted.NewVehicles : sorted.NewMechs).insert(change.Path);
                    }
                }
                else if (path.ends_with(".abl"))
                {
                    sorted.Scripts++;
                }
                else if (path.starts_with(WarriorFolder))
                {
                    sorted.Crews.insert(change.Path);
                }
                else if (path.starts_with("data/missions/"))
                {
                    sorted.Missions++;
                }
                else
                {
                    (path.starts_with("data/art/")      ? sorted.Pictures
                     : path.starts_with("data/sound/")  ? sorted.Sounds
                     : path.starts_with("data/movies/") ? sorted.Movies
                                                        : sorted.OtherFiles)++;
                }

                break;
            }
        }
    }

    // A vehicle's two sides, where they change alike.
    for (MCThingChanged& vehicle : sorted.Vehicles)
    {
        const auto left = std::ranges::find(vehicle.Values, LeftArmor, &MCValue::What);
        const auto right = std::ranges::find(vehicle.Values, RightArmor, &MCValue::What);

        if (left != vehicle.Values.end() && right != vehicle.Values.end() && left->Was == right->Was &&
            left->Now == right->Now)
        {
            left->What = SideArmor;
            vehicle.Values.erase(right);
        }
    }

    // A 'Mech's armor, of all its places.
    for (MCThingChanged& mech : sorted.Mechs)
    {
        if (const auto armor = std::ranges::find(mech.Values, "Armor", &MCValue::What); armor != mech.Values.end())
        {
            const MCFitText unit(TextOf(_Base.Read(mech.Key)));
            double was = 0;
            double now = 0;

            for (const MCFitEntry& entry : unit.Entries())
            {
                if (Lowered(entry.Block) == "maxarmorpoints")
                {
                    const double own = unit.Number(entry.Block, entry.Name).value_or(0);
                    const auto change = std::ranges::find_if(mod.Changes,
                                                             [&](const MCModChange& other)
                                                             {
                                                                 return other.Kind == MCModKind::Entry &&
                                                                        other.Path == mech.Key &&
                                                                        Lowered(other.Item) == "maxarmorpoints" &&
                                                                        Lowered(other.Name) == Lowered(entry.Name);
                                                             });
                    was += own;
                    now += change == mod.Changes.end()
                               ? own
                               : MCFitText(std::format("[A]\nl a={}\n", change->Now.value_or("")))
                                     .Number("A", "a")
                                     .value_or(own);
                }
            }

            armor->Was = ShownValue(std::format("{}", std::lround(was)));
            armor->Now = ShownValue(std::format("{}", std::lround(now)));
        }
    }

    sorted.PartNames = names.size();
    return sorted;
}

namespace
{
    /// <summary>In the labels' order, whatever the file's.</summary>
    void SortValues(std::vector<MCThingChanged>& things, std::span<const MCLabel> labels)
    {
        for (MCThingChanged& thing : things)
        {
            std::ranges::stable_sort(
                thing.Values, {}, [labels](const MCValue& value)
                { return std::ranges::find(labels, value.What, &MCLabel::Shown) - labels.begin(); });
        }
    }

    class MCPageWriting
    {
    public:
        void Group(std::string_view name, bool values)
        {
            _Rows.push_back({.Group = std::string(name), .Columns = values && !_Headed});
            _Headed = _Headed || values;
        }

        void Value(MCModsRow value) { _Rows.push_back(std::move(value)); }
        void Say(std::string text) { _Rows.push_back({.Text = std::move(text)}); }

        void Things(std::string_view group, std::vector<MCThingChanged> things, std::span<const MCLabel> labels,
                    std::string_view one, std::string_view many)
        {
            if (things.empty())
            {
                return;
            }

            SortValues(things, labels);
            const auto shown = static_cast<size_t>(
                std::ranges::count_if(things, [](const MCThingChanged& thing) { return !thing.Values.empty(); }));

            if (things.size() > MostShown || shown == 0)
            {
                Group(group, false);
                Say(Summary(things, one, many));
                return;
            }

            Group(group, true);
            std::vector<std::string> others;

            for (const MCThingChanged& thing : things)
            {
                bool isFirst = true;

                for (const MCValue& value : thing.Values)
                {
                    _Rows.push_back({.Item = std::exchange(isFirst, false) ? thing.Name : std::string(),
                                     .What = value.What,
                                     .Was = value.Was,
                                     .Now = value.Now});
                }

                if (thing.Values.empty())
                {
                    others.push_back(thing.Name);
                }
            }

            if (!others.empty())
            {
                Say(others.size() <= MostNamed
                        ? std::format("Other changes to {}.", Listed(others))
                        : std::format("Other changes to {}.", Counted(others.size(), one, many)));
            }
        }

        std::vector<MCModsRow> Done() { return std::move(_Rows); }

    private:
        /// <summary>"57 changed: 48 with other damage, 39 with another price."</summary>
        static std::string Summary(std::span<const MCThingChanged> things, std::string_view one, std::string_view many)
        {
            std::vector<std::pair<std::string, size_t>> counts;

            for (const MCThingChanged& thing : things)
            {
                std::set<std::string> seen;

                for (const MCValue& value : thing.Values)
                {
                    if (!seen.insert(value.Many).second)
                    {
                        continue;
                    }

                    const auto found = std::ranges::find(counts, value.Many, &std::pair<std::string, size_t>::first);
                    found != counts.end() ? found->second++ : counts.emplace_back(value.Many, 1).second;
                }
            }

            std::ranges::stable_sort(counts, std::greater(), &std::pair<std::string, size_t>::second);
            counts.resize((std::min)(counts.size(), MostNamed));
            std::vector<std::string> words;
            std::ranges::transform(counts, std::back_inserter(words), [](const auto& count)
                                   { return std::format("{} with other {}", count.second, count.first); });
            const std::string all = Counted(things.size(), one, many);
            return words.empty() ? std::format("Changes {}.", all) : std::format("Changes {}: {}.", all, Listed(words));
        }

        std::vector<MCModsRow> _Rows;
        bool _Headed = false;
    };
}

std::vector<MCModsRow> MCModsWords::PageOf(const MCModRead& mod) const
{
    const MCSorted sorted = Sorted(mod);
    MCPageWriting page;
    page.Things("Weapons", sorted.Weapons, PartLabels, "weapon", "weapons");
    page.Things("Other parts", sorted.Parts, PartLabels, "part", "parts");
    page.Things("'Mechs", sorted.Mechs, UnitLabels, "'Mech", "'Mechs");
    page.Things("Vehicles", sorted.Vehicles, UnitLabels, "vehicle", "vehicles");

    if (sorted.IsShop)
    {
        // Of each kind: by their names when they're few parts, else how many.
        const auto said = [&](std::string_view verb, auto of) -> std::string
        {
            std::vector<std::string> things;
            const std::set<std::string>& parts = sorted.SoldParts.*of;

            if (parts.size() <= MostNamed)
            {
                std::ranges::transform(parts, std::back_inserter(things), [&](const std::string& part)
                                       { return std::format("the {}", PartOf(part, std::span(&mod, 1))); });
            }
            else
            {
                things.push_back(Counted(parts.size(), "part", "parts"));
            }

            if (const size_t mechs = (sorted.SoldMechs.*of).size(); mechs > 0)
            {
                things.push_back(Counted(mechs, "'Mech", "'Mechs"));
            }

            if (const size_t vehicles = (sorted.SoldVehicles.*of).size(); vehicles > 0)
            {
                things.push_back(Counted(vehicles, "vehicle", "vehicles"));
            }

            return things.empty() ? std::string() : std::format("{} {}.", verb, Listed(things));
        };

        const std::string added = said("Adds", &MCShopChange::Added);
        const std::string gone = said("Takes out", &MCShopChange::Gone);
        const std::string changed = said("Other numbers of", &MCShopChange::Changed);
        page.Group("The shop", false);

        for (const std::string& sentence : {added, gone, changed})
        {
            if (!sentence.empty())
            {
                page.Say(sentence);
            }
        }

        if (added.empty() && gone.empty() && changed.empty())
        {
            page.Say("Other MechWarriors for hire.");
        }
    }

    if (sorted.Points.has_value() || sorted.Company || sorted.Spares)
    {
        page.Group("New campaigns", sorted.Points.has_value());

        if (sorted.Points.has_value())
        {
            page.Value({.Item = "Resource points", .Was = sorted.Points->first, .Now = sorted.Points->second});
        }

        if (sorted.Company)
        {
            page.Say("Start with other 'Mechs, vehicles or MechWarriors.");
        }

        if (sorted.Spares)
        {
            page.Say("Start with other spare parts.");
        }
    }

    std::vector<std::string> added = sorted.NewWeapons;
    std::ranges::copy(sorted.NewParts, std::back_inserter(added));
    std::vector<std::string> units;

    if (!sorted.NewMechs.empty())
    {
        units.push_back(Counted(sorted.NewMechs.size(), "'Mech", "'Mechs"));
    }

    if (!sorted.NewVehicles.empty())
    {
        units.push_back(Counted(sorted.NewVehicles.size(), "vehicle", "vehicles"));
    }

    if (!added.empty() || !units.empty())
    {
        page.Group("New", false);

        if (added.size() > MostNamed)
        {
            added = {Counted(added.size(), "part", "parts")};
        }

        std::ranges::copy(units, std::back_inserter(added));
        page.Say(std::format("{}.", Listed(added)));
    }

    std::vector<std::string> also;
    const auto count = [&also](size_t counted, std::string_view one, std::string_view many)
    {
        if (counted > 0)
        {
            also.push_back(Counted(counted, one, many));
        }
    };

    count(sorted.PartNames, "part name", "part names");
    count(sorted.Placed.size(), "part's place in the shop", "parts' places in the shop");
    count(sorted.PartPictures.size(), "part with another picture", "parts with other pictures");
    count(sorted.Catalogue ? 1 : 0, "list of parts", "lists of parts");
    count(sorted.Texts.size(), "description", "descriptions");
    count(sorted.Crews.size(), "pilot or crew", "pilots and crews");
    count(sorted.Pictures, "picture", "pictures");
    count(sorted.Sounds, "sound", "sounds");
    count(sorted.Movies, "movie", "movies");
    count(sorted.Scripts, "script", "scripts");
    count(sorted.Missions, "mission file", "mission files");
    count(sorted.OtherFiles, "other file", "other files");

    if (!also.empty())
    {
        page.Group("Also", false);
        page.Say(std::format("{}.", Listed(also)));
    }

    return page.Done();
}

std::string MCModsWords::LineOf(const MCModRead& mod) const
{
    const MCSorted sorted = Sorted(mod);
    std::vector<std::string> things;
    const auto count = [&things](size_t counted, std::string_view one, std::string_view many)
    {
        if (counted > 0)
        {
            things.push_back(Counted(counted, one, many));
        }
    };

    count(sorted.Weapons.size(), "weapon", "weapons");
    count(sorted.NewWeapons.size(), "new weapon", "new weapons");
    count(sorted.Mechs.size() + sorted.NewMechs.size(), "'Mech", "'Mechs");
    count(sorted.Vehicles.size() + sorted.NewVehicles.size(), "vehicle", "vehicles");
    count(sorted.Parts.size() + sorted.NewParts.size(), "part", "parts");

    if (sorted.IsShop)
    {
        things.emplace_back("the shop");
    }

    if (sorted.Points.has_value() || sorted.Company || sorted.Spares)
    {
        things.emplace_back("new campaigns");
    }

    // What a mod of pictures or sounds has, which the others only bring along.
    if (things.empty())
    {
        count(sorted.Pictures, "picture", "pictures");
        count(sorted.Sounds, "sound", "sounds");
        count(sorted.Movies, "movie", "movies");
        count(sorted.Crews.size(), "pilot or crew", "pilots and crews");
        count(sorted.Missions, "mission file", "mission files");
        count(sorted.Scripts, "script", "scripts");
        count(sorted.PartNames, "part name", "part names");
        count(sorted.Placed.size(), "part's place in the shop", "parts' places in the shop");
        count(sorted.PartPictures.size(), "part with another picture", "parts with other pictures");
        count(sorted.Catalogue ? 1 : 0, "list of parts", "lists of parts");
        count(sorted.Texts.size(), "description", "descriptions");
        count(sorted.OtherFiles, "other file", "other files");
    }

    things.resize((std::min)(things.size(), MostNamed));
    std::string line;

    for (const std::string& thing : things)
    {
        line += line.empty() ? "" : ", ";
        line += thing;
    }

    return line.empty() ? "Changes nothing in the game" : line;
}

std::string MCModsWords::ThingsOf(std::span<const MCModClash> clashes, std::span<const MCModRead> mods) const
{
    std::vector<std::string> things;
    bool isShop = false;
    bool isStart = false;
    bool isCatalogue = false;
    size_t files = 0;

    for (const MCModClash& clash : clashes)
    {
        std::string thing;

        switch (clash.Kind)
        {
            case MCModKind::Part:
            case MCModKind::PartValue:
                thing = PartOf(clash.Item, mods);
                break;
            case MCModKind::Sold:
            case MCModKind::Order:
                isShop = true;
                break;
            case MCModKind::Stock:
                (clash.Path.starts_with(StartFolder) ? isStart : isCatalogue) = true;
                break;
            case MCModKind::Points:
            case MCModKind::Company:
                isStart = true;
                break;
            default:
            {
                if (clash.Path.starts_with(ProfileFolder))
                {
                    thing = UnitOf(clash.Path);
                }
                else
                {
                    files++;
                }

                break;
            }
        }

        if (!thing.empty() && !std::ranges::contains(things, thing))
        {
            things.push_back(std::move(thing));
        }
    }

    if (things.size() > MostNamed)
    {
        const size_t more = things.size() - (MostNamed - 1);
        things.resize(MostNamed - 1);
        things.push_back(std::format("{} more", more));
    }

    if (!things.empty())
    {
        things.front().insert(0, "the ");
    }

    if (isShop)
    {
        things.emplace_back("the shop");
    }

    if (isStart)
    {
        things.emplace_back("how a campaign starts");
    }

    if (isCatalogue)
    {
        things.emplace_back("the list of parts");
    }

    if (files > 0)
    {
        things.push_back(files == 1 ? "a picture, sound or text" : std::format("{} pictures, sounds or texts", files));
    }

    return Listed(things);
}
