#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mission/MCMissionForce.h"
#include "mission/MCUnitEquipment.h"

class MissionStock;

// Port-only (Redux HD; the workspace's SPEC-mission-files.md): what the boxes of a unit's equipment, a solo mission's
// starting force, its shop and a building's salvage change, and how, without their windows (EquipmentDialog,
// StartingForceDialog, ShopDialog, SalvageDialog).

/// <summary><paramref name="mistake"/> as a sentence of its own: with a capital and a full stop.</summary>
std::string sentenceOf(std::string_view mistake);

/// <summary>A unit's own equipment as a box changes it.</summary>
class EquipmentEdit
{
public:
    /// <summary>A part the unit can take, and what one weighs with its ammunition.</summary>
    struct Part
    {
        std::string name;
        double tons = 0.0;
    };

    /// <summary>
    /// A unit of <paramref name="type"/> ("Mad Cat A") with <paramref name="equipment"/>, none for what it comes with.
    /// </summary>
    EquipmentEdit(MissionStock& stock, std::string type, std::optional<std::vector<MCNamedCount>> equipment);

    /// <summary>The parts it can take, whatever it has room for, in the game's order.</summary>
    const std::vector<Part>& offered() const { return _offered; }
    /// <summary>Every weapon, sensor, ECM and probe it has.</summary>
    const std::vector<MCNamedCount>& has() const { return _has; }
    /// <summary>The tons one <paramref name="part"/> weighs with its ammunition.</summary>
    double tonsOf(std::string_view part) const;

    /// <summary>Puts one more on it; a sensor, ECM or probe takes the place of the one it has, as it can have one.</summary>
    void add(std::string_view part);
    void takeOff(std::string_view part);
    /// <summary>Gives it what its type comes with.</summary>
    void reset();
    /// <summary>Whether it has what its type comes with.</summary>
    bool isStock() const;

    /// <summary>The tons it has left, none when it's too heavy, and what's wrong with what it has.</summary>
    const MCEquippedUnit& checked() const { return _checked; }
    /// <summary>What it has as the mission keeps it; none for what its type comes with.</summary>
    std::optional<std::vector<MCNamedCount>> equipment() const;

private:
    /// <summary>What it has, a line each part, as the mission keeps it: with the sensors taken off it.</summary>
    std::vector<MCNamedCount> lines() const;
    void check();

    MissionStock& _stock;
    std::string _type;
    /// <summary>Its type's file; none when the game has none.</summary>
    std::optional<std::string> _profile;
    /// <summary>What it was given, and what it had with it.</summary>
    std::optional<std::vector<MCNamedCount>> _given;
    std::vector<MCNamedCount> _start;
    std::vector<MCNamedCount> _comesWith;
    std::vector<MCNamedCount> _has;
    std::vector<Part> _offered;
    MCEquippedUnit _checked;
};

/// <summary>What a force or a shop can have.</summary>
enum class ForceKind : int32_t
{
    Mech,
    Vehicle,
    Pilot,
    Part,
};

/// <summary>One of them, by the name the game shows.</summary>
struct ForceThing
{
    std::string name;
    ForceKind kind = ForceKind::Part;
    /// <summary>A unit's or a pilot's file, by its name; none for a part.</summary>
    std::string profile;
};

/// <summary>All there are: the 'Mechs and vehicles the game has files of, the pilots of 1998's shops, and the parts.</summary>
std::vector<ForceThing> forceThings(MissionStock& stock);
/// <summary>The parts among them, all that a building's salvage can have.</summary>
std::vector<ForceThing> partThings(MissionStock& stock);

/// <summary>A solo mission's starting force as a box changes it.</summary>
class ForceEdit
{
public:
    /// <summary>A line of the force: units, then pilots, then parts.</summary>
    struct Line
    {
        std::string name;
        int32_t number = 1;
        /// <summary>A unit's equipment isn't what its type comes with.</summary>
        bool hasOwnEquipment = false;
    };

    /// <summary>The force <paramref name="force"/>, which can have <paramref name="mostParts"/> of each part.</summary>
    explicit ForceEdit(MCMissionForce force, int32_t mostParts = MCForceLimit::Copies);

    const MCMissionForce& force() const { return _force; }
    std::vector<Line> lines() const;
    /// <summary>Whether the force can have <paramref name="thing"/>: a pilot once.</summary>
    bool canAdd(const ForceThing& thing) const;
    /// <summary>Adds one <paramref name="thing"/>: to its line, a unit's with what its type comes with, or as a new one.</summary>
    /// <returns>Its line.</returns>
    size_t add(const ForceThing& thing);
    void remove(size_t line);
    /// <summary>The most of line <paramref name="line"/> the force can have, and the number it has.</summary>
    int32_t mostOf(size_t line) const;
    void setNumber(size_t line, int32_t number);
    /// <summary>The unit of line <paramref name="line"/>; none when it's another thing's.</summary>
    const MCStartingUnit* unitOf(size_t line) const;
    void setEquipment(size_t line, std::optional<std::vector<MCNamedCount>> equipment);
    /// <summary>What's wrong with it; empty for nothing.</summary>
    std::string mistake() const;

private:
    MCMissionForce _force;
    int32_t _mostParts;
};

/// <summary>A solo mission's shop as a box changes it.</summary>
class ShopEdit
{
public:
    /// <summary>A thing it can sell, and how many (<see cref="MCShopCount"/>), a pilot one or none.</summary>
    struct Line
    {
        std::string name;
        ForceKind kind = ForceKind::Part;
        /// <summary>What the shop it starts from sells.</summary>
        int32_t starts = MCShopCount::None;
        int32_t forSale = MCShopCount::None;
    };

    /// <summary>
    /// <paramref name="shop"/>, which starts from <paramref name="base"/>, its technology base's, when it doesn't say.
    /// </summary>
    ShopEdit(MissionStock& stock, MCMissionShop shop, MCShopStart base);

    const MCMissionShop& shop() const { return _shop; }
    const std::vector<Line>& lines() const { return _lines; }
    MCShopStart start() const;
    /// <summary>Starts it from another; the lines that say what they sell keep that.</summary>
    void setStart(MCShopStart start);
    /// <summary>Sells <paramref name="count"/> of line <paramref name="line"/>.</summary>
    void setForSale(size_t line, int32_t count);

private:
    std::vector<MCNamedCount>& changesOf(ForceKind kind);
    /// <summary>Lists what it sells: what it starts from does, and its changes.</summary>
    void readStart();

    MissionStock& _stock;
    MCMissionShop _shop;
    MCShopStart _base;
    /// <summary>Whether it said what it starts from before the box changed it.</summary>
    bool _saidStart;
    std::vector<ForceThing> _things;
    std::vector<Line> _lines;
};
