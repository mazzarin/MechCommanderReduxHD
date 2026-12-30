#include "stdafx.h"
#include "MissionForceEdit.h"

#include "MissionFile.h"
#include "MissionStock.h"
#include "logistics/MCRefitRules.h"

#include <cctype>
#include <expected>
#include <format>
#include <span>
#include <utility>

namespace
{
    /// <summary>The part <paramref name="name"/> names; none for a name the game hasn't.</summary>
    const MCMasterComponent* partNamed(MissionStock& stock, std::string_view name)
    {
        const std::expected<uint8_t, std::string> id = MCPartNamed(stock.parts(), name);
        return id.has_value() ? &stock.parts()[*id] : nullptr;
    }

    /// <summary>What <paramref name="count"/> is of <paramref name="lines"/>'s part of this name; 0 without one.</summary>
    int32_t countOf(const std::vector<MCNamedCount>& lines, std::string_view name)
    {
        const auto line = std::ranges::find(lines, name, &MCNamedCount::Name);
        return line != lines.end() ? line->Count : 0;
    }

    /// <summary>
    /// What a unit that comes with <paramref name="comesWith"/> has with <paramref name="equipment"/>: its weapons, and the
    /// sensor, ECM and probe of its type where the list doesn't have another or takes it off.
    /// </summary>
    std::vector<MCNamedCount> equippedWith(MissionStock& stock, const std::vector<MCNamedCount>& comesWith,
                                           const std::vector<MCNamedCount>& equipment)
    {
        std::vector<MCNamedCount> has;
        std::vector<MCNamedCount> sensors;
        std::vector<MCComponentForm> settled;

        for (const MCNamedCount& line : equipment)
        {
            const MCMasterComponent* part = partNamed(stock, line.Name);
            const bool isSensor = part != nullptr && MCRefitRules::IsEquipment(part->Form);

            if (line.Count > 0)
            {
                // A name the game hasn't stays as it is, for its mistake.
                const std::string name = part != nullptr ? MCPartName(*part) : line.Name;
                (isSensor ? sensors : has).push_back({.Name = name, .Count = line.Count});
            }

            if (isSensor && (line.Count > 0 || countOf(comesWith, MCPartName(*part)) > 0))
            {
                settled.push_back(part->Form);
            }
        }

        for (const MCNamedCount& line : comesWith)
        {
            if (const MCMasterComponent* part = partNamed(stock, line.Name);
                part != nullptr && MCRefitRules::IsEquipment(part->Form) && !std::ranges::contains(settled, part->Form))
            {
                has.push_back(line);
            }
        }

        std::ranges::move(sensors, std::back_inserter(has));
        return has;
    }

    /// <summary>The line of <paramref name="lines"/> of this name; their end without one.</summary>
    template <typename Lines> auto lineOf(Lines& lines, std::string_view name)
    {
        return std::ranges::find_if(lines, [name](const MCNamedCount& line) { return MCIsSameName(line.Name, name); });
    }

    bool areSame(const std::vector<MCNamedCount>& a, const std::vector<MCNamedCount>& b)
    {
        return a.size() == b.size() && std::ranges::is_permutation(a, b);
    }
}

std::string sentenceOf(std::string_view mistake)
{
    std::string sentence(mistake);

    if (!sentence.empty())
    {
        sentence.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(sentence.front())));
        sentence += '.';
    }

    return sentence;
}

EquipmentEdit::EquipmentEdit(MissionStock& stock, std::string type, std::optional<std::vector<MCNamedCount>> equipment)
    : _stock(stock), _type(std::move(type)), _given(std::move(equipment))
{
    if (const std::expected<UnitProfiles, std::string> named = unitProfilesNamed(_type); named.has_value())
    {
        _profile = _stock.profile(named->own);
    }

    _comesWith = _profile.has_value() ? MCEquipmentOf(*_profile, _stock.parts()) : std::vector<MCNamedCount>();
    _start = _given.has_value() ? equippedWith(_stock, _comesWith, *_given) : _comesWith;
    _has = _start;

    for (const std::string& name : _profile.has_value() ? _stock.partNames() : std::vector<std::string>())
    {
        // One part alone: what's wrong with it is that a unit of this type can't have it.
        const MCNamedCount one{.Name = name};
        const MCEquippedUnit with = MCEquipUnit(*_profile, std::span(&one, 1), _stock.parts());

        if (!std::ranges::contains(with.Mistakes, name, &MCEquipmentMistake::Part))
        {
            _offered.push_back({.name = name, .tons = tonsOf(name)});
        }
    }

    check();
}

double EquipmentEdit::tonsOf(std::string_view part) const
{
    const std::expected<uint8_t, std::string> id = MCPartNamed(_stock.parts(), part);
    return id.has_value() ? static_cast<double>(MCRefitRules::FittedTons(_stock.parts(), *id)) : 0.0;
}

void EquipmentEdit::add(std::string_view part)
{
    const MCMasterComponent* added = partNamed(_stock, part);

    if (added == nullptr)
    {
        return;
    }

    if (MCRefitRules::IsEquipment(added->Form))
    {
        std::erase_if(_has,
                      [&](const MCNamedCount& line)
                      {
                          const MCMasterComponent* other = partNamed(_stock, line.Name);
                          return other != nullptr && other->Form == added->Form;
                      });
        _has.push_back({.Name = std::string(part)});
    }
    else if (const auto line = std::ranges::find(_has, part, &MCNamedCount::Name); line != _has.end())
    {
        line->Count++;
    }
    else
    {
        // The weapons come first.
        const auto sensor = std::ranges::find_if(_has,
                                                 [this](const MCNamedCount& other)
                                                 {
                                                     const MCMasterComponent* its = partNamed(_stock, other.Name);
                                                     return its != nullptr && MCRefitRules::IsEquipment(its->Form);
                                                 });
        _has.insert(sensor, {.Name = std::string(part)});
    }

    check();
}

void EquipmentEdit::takeOff(std::string_view part)
{
    const auto line = std::ranges::find(_has, part, &MCNamedCount::Name);

    if (line == _has.end())
    {
        return;
    }

    if (--line->Count <= 0)
    {
        _has.erase(line);
    }

    check();
}

void EquipmentEdit::reset()
{
    _has = _comesWith;
    check();
}

bool EquipmentEdit::isStock() const
{
    return areSame(_has, _comesWith);
}

std::vector<MCNamedCount> EquipmentEdit::lines() const
{
    std::vector<MCNamedCount> lines;
    std::vector<MCComponentForm> forms;

    for (const MCNamedCount& line : _has)
    {
        const MCMasterComponent* part = partNamed(_stock, line.Name);
        const bool isSensor = part != nullptr && MCRefitRules::IsEquipment(part->Form);

        if (isSensor)
        {
            forms.push_back(part->Form);
        }

        // The type's own sensor stays without being named.
        if (!isSensor || countOf(_comesWith, line.Name) != line.Count)
        {
            lines.push_back(line);
        }
    }

    for (const MCNamedCount& line : _comesWith)
    {
        if (const MCMasterComponent* part = partNamed(_stock, line.Name);
            part != nullptr && MCRefitRules::IsEquipment(part->Form) && !std::ranges::contains(forms, part->Form))
        {
            lines.push_back({.Name = line.Name, .Count = 0});
        }
    }

    return lines;
}

void EquipmentEdit::check()
{
    _checked = _profile.has_value()
                   ? MCEquipUnit(*_profile, isStock() ? _comesWith : lines(), _stock.parts())
                   : MCEquippedUnit{
                         .Mistakes = {{.Part = "", .What = std::format("the game has no file of a \"{}\"", _type)}}};
}

std::optional<std::vector<MCNamedCount>> EquipmentEdit::equipment() const
{
    // What wasn't changed stays as it was written.
    if (areSame(_has, _start))
    {
        return _given;
    }

    return isStock() ? std::nullopt : std::optional(lines());
}

std::vector<ForceThing> forceThings(MissionStock& stock)
{
    std::vector<ForceThing> things;

    for (const ForceKind kind : {ForceKind::Mech, ForceKind::Vehicle})
    {
        for (const NamedUnitType& type : namedUnitTypes())
        {
            if (type.profiles.variants.empty() == (kind == ForceKind::Vehicle) && stock.hasProfile(type.profiles.own))
            {
                things.push_back({.name = type.name, .kind = kind, .profile = type.profiles.own});
            }
        }
    }

    for (const MissionStock::Pilot& pilot : stock.pilots())
    {
        things.push_back({.name = pilot.callsign, .kind = ForceKind::Pilot, .profile = pilot.profile});
    }

    std::ranges::move(partThings(stock), std::back_inserter(things));
    return things;
}

std::vector<ForceThing> partThings(MissionStock& stock)
{
    std::vector<ForceThing> parts;
    std::ranges::transform(stock.partNames(), std::back_inserter(parts), [](const std::string& part)
                           { return ForceThing{.name = part, .kind = ForceKind::Part, .profile = {}}; });
    return parts;
}

ForceEdit::ForceEdit(MCMissionForce force, int32_t mostParts) : _force(std::move(force)), _mostParts(mostParts)
{
}

std::vector<ForceEdit::Line> ForceEdit::lines() const
{
    std::vector<Line> lines;
    std::ranges::transform(
        _force.Units, std::back_inserter(lines), [](const MCStartingUnit& unit)
        { return Line{.name = unit.Type, .number = unit.Number, .hasOwnEquipment = unit.Equipment.has_value()}; });
    std::ranges::transform(_force.Pilots, std::back_inserter(lines),
                           [](const std::string& pilot) { return Line{.name = pilot}; });
    std::ranges::transform(_force.Parts, std::back_inserter(lines),
                           [](const MCNamedCount& part) { return Line{.name = part.Name, .number = part.Count}; });
    return lines;
}

bool ForceEdit::canAdd(const ForceThing& thing) const
{
    return thing.kind != ForceKind::Pilot || std::ranges::none_of(_force.Pilots, [&thing](const std::string& pilot)
                                                                  { return MCIsSameName(pilot, thing.name); });
}

size_t ForceEdit::add(const ForceThing& thing)
{
    const size_t units = _force.Units.size();
    const size_t pilots = _force.Pilots.size();

    switch (thing.kind)
    {
        case ForceKind::Pilot:
        {
            const auto pilot = std::ranges::find_if(_force.Pilots, [&thing](const std::string& other)
                                                    { return MCIsSameName(other, thing.name); });
            const auto place = static_cast<size_t>(pilot - _force.Pilots.begin());

            if (pilot == _force.Pilots.end())
            {
                _force.Pilots.push_back(thing.name);
            }

            return units + place;
        }

        case ForceKind::Part:
        {
            const auto part = lineOf(_force.Parts, thing.name);
            const auto place = static_cast<size_t>(part - _force.Parts.begin());

            if (part == _force.Parts.end())
            {
                _force.Parts.push_back({.Name = thing.name});
            }
            else
            {
                part->Count = (std::min)(part->Count + 1, _mostParts);
            }

            return units + pilots + place;
        }

        default:
        {
            const auto unit =
                std::ranges::find_if(_force.Units, [&thing](const MCStartingUnit& other)
                                     { return !other.Equipment.has_value() && MCIsSameName(other.Type, thing.name); });
            const auto place = static_cast<size_t>(unit - _force.Units.begin());

            if (unit == _force.Units.end())
            {
                _force.Units.push_back({.Type = thing.name, .Number = 1, .Equipment = std::nullopt});
            }
            else
            {
                unit->Number = (std::min)(unit->Number + 1, MCForceLimit::Owned);
            }

            return place;
        }
    }
}

void ForceEdit::remove(size_t line)
{
    const auto from = [](auto& things, size_t place) { things.erase(things.begin() + static_cast<ptrdiff_t>(place)); };
    const size_t units = _force.Units.size();
    const size_t others = units + _force.Pilots.size();

    if (line < units)
    {
        from(_force.Units, line);
    }
    else if (line < others)
    {
        from(_force.Pilots, line - units);
    }
    else if (line < others + _force.Parts.size())
    {
        from(_force.Parts, line - others);
    }
}

int32_t ForceEdit::mostOf(size_t line) const
{
    const size_t units = _force.Units.size();

    if (line < units)
    {
        return MCForceLimit::Owned;
    }

    return line < units + _force.Pilots.size() ? 1 : _mostParts;
}

void ForceEdit::setNumber(size_t line, int32_t number)
{
    const int32_t kept = (std::clamp)(number, 1, mostOf(line));
    const size_t others = _force.Units.size() + _force.Pilots.size();

    if (line < _force.Units.size())
    {
        _force.Units[line].Number = kept;
    }
    else if (line >= others && line - others < _force.Parts.size())
    {
        _force.Parts[line - others].Count = kept;
    }
}

const MCStartingUnit* ForceEdit::unitOf(size_t line) const
{
    return line < _force.Units.size() ? &_force.Units[line] : nullptr;
}

void ForceEdit::setEquipment(size_t line, std::optional<std::vector<MCNamedCount>> equipment)
{
    if (line < _force.Units.size())
    {
        _force.Units[line].Equipment = std::move(equipment);
    }
}

std::string ForceEdit::mistake() const
{
    return sentenceOf(MCTooManyUnits(_force).value_or(""));
}

ShopEdit::ShopEdit(MissionStock& stock, MCMissionShop shop, MCShopStart base)
    : _stock(stock)
    , _shop(std::move(shop))
    , _base(base)
    , _saidStart(_shop.Start.has_value())
    , _things(forceThings(stock))
{
    readStart();
}

MCShopStart ShopEdit::start() const
{
    return _shop.Start.has_value() ? static_cast<MCShopStart>(*_shop.Start) : _base;
}

void ShopEdit::setStart(MCShopStart start)
{
    // A shop that didn't say goes on taking its technology base's.
    _shop.Start = start == _base && !_saidStart ? std::nullopt : std::optional(static_cast<int32_t>(start));
    readStart();
}

std::vector<MCNamedCount>& ShopEdit::changesOf(ForceKind kind)
{
    switch (kind)
    {
        case ForceKind::Pilot:
            return _shop.Pilots;
        case ForceKind::Part:
            return _shop.Parts;
        default:
            return _shop.Units;
    }
}

void ShopEdit::readStart()
{
    const MCShopFile shop = _stock.shop(start());
    std::vector<MCProfileCount> units = shop.Vehicles;

    for (const MCShopFile::MCMech& mech : shop.Mechs)
    {
        std::ranges::copy(mech, std::back_inserter(units));
    }

    _lines.clear();

    for (const ForceThing& thing : _things)
    {
        const auto isIts = [&thing](std::string_view profile) { return MCIsSameName(profile, thing.profile); };
        Line line{.name = thing.name, .kind = thing.kind};

        if (thing.kind == ForceKind::Pilot)
        {
            line.starts = std::ranges::any_of(shop.Pilots, isIts) ? 1 : MCShopCount::None;
        }
        else if (thing.kind == ForceKind::Part)
        {
            const std::expected<uint8_t, std::string> id = MCPartNamed(_stock.parts(), thing.name);
            const auto part = std::ranges::find(shop.Parts, id.value_or(0), &MCPartCount::MasterID);
            line.starts = id.has_value() && part != shop.Parts.end() ? part->Count : MCShopCount::None;
        }
        else if (const auto unit = std::ranges::find_if(units, isIts, &MCProfileCount::Profile); unit != units.end())
        {
            line.starts = unit->Count;
        }

        const std::vector<MCNamedCount>& changes = changesOf(thing.kind);
        const auto change = lineOf(changes, thing.name);
        line.forSale = change != changes.end() ? change->Count : line.starts;
        _lines.push_back(std::move(line));
    }

    // One that goes by the name of its file, as a copied mission's can.
    for (const MCNamedCount& pilot : _shop.Pilots)
    {
        if (std::ranges::none_of(_lines, [&pilot](const Line& line) { return MCIsSameName(line.name, pilot.Name); }))
        {
            _lines.push_back({.name = pilot.Name, .kind = ForceKind::Pilot, .forSale = pilot.Count});
        }
    }
}

void ShopEdit::setForSale(size_t line, int32_t count)
{
    if (line >= _lines.size())
    {
        return;
    }

    if (_lines[line].kind == ForceKind::Pilot && count != MCShopCount::None)
    {
        count = 1;
    }

    if (_lines[line].forSale == count)
    {
        return;
    }

    _lines[line].forSale = count;
    std::vector<MCNamedCount>& changes = changesOf(_lines[line].kind);
    const auto change = lineOf(changes, _lines[line].name);

    if (count == _lines[line].starts)
    {
        if (change != changes.end())
        {
            changes.erase(change);
        }
    }
    else if (change != changes.end())
    {
        change->Count = count;
    }
    else
    {
        changes.push_back({.Name = _lines[line].name, .Count = count});
    }
}
