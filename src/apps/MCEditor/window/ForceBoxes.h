#pragma once

#include "MissionForceEdit.h"
#include "MissionStock.h"
#include "window/FormBox.h"
#include "window/NumberField.h"
#include "window/PickList.h"

#include <span>
#include <string>
#include <vector>

// Port-only (Redux HD): the boxes of a solo mission's starting force and shop, of a unit's equipment and of a building's
// salvage, on the systems without MFC, over MissionForceEdit as StartingForceDialog, ShopDialog, EquipmentDialog and
// SalvageDialog are Windows'.

/// <summary>A unit's own weapons and sensors: what it has, and the parts it can take, with a search.</summary>
class EquipmentBox final : public FormBox
{
public:
    /// <summary>
    /// The equipment <paramref name="equipment"/> (none: as it comes) of <paramref name="units"/> units of
    /// <paramref name="type"/>, which <paramref name="stock"/> knows for as long as the box is there.
    /// </summary>
    EquipmentBox(MissionStock& stock, const std::string& type, std::optional<std::vector<MCNamedCount>> equipment,
                 size_t units);

    const char* file() const override { return "equipment.rml"; }
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    void accept() override;
    void enter() override;
    void update() override;

    /// <summary>What the unit has, once accepted; none for what its type comes with.</summary>
    std::optional<std::vector<MCNamedCount>> equipment() const { return _edit.equipment(); }
    /// <summary>Whether that's something else than it had as the box opened.</summary>
    bool isChanged() const { return _edit.equipment() != _before; }

private:
    void fill() override;
    /// <summary>Lists what the unit has, says what's left and what's wrong, and enables what can be done.</summary>
    void showUnit();
    void enableButtons();
    void add();
    void takeOff();

    EquipmentEdit _edit;
    std::optional<std::vector<MCNamedCount>> _before;
    std::string _type;
    size_t _units;
    PickList _has;
    PickList _parts;
};

/// <summary>
/// A box of things to give a solo mission's player: those given and how many of each on the left, and all there are to add
/// on the right, with a search.
/// </summary>
class ThingsBox : public FormBox
{
public:
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    void accept() override;
    void enter() override;
    void update() override;

protected:
    /// <summary>What there is to add, of what the game has.</summary>
    using ThingsOf = std::vector<ForceThing> (*)(MissionStock& stock);

    /// <summary>
    /// The things of <paramref name="edit"/>. The columns are the first of name, number and equipment, of
    /// <paramref name="given"/>, and of name and kind, of <paramref name="offered"/>.
    /// </summary>
    ThingsBox(ForceEdit edit, ThingsOf thingsOf, std::span<const PickList::Column> given,
              std::span<const PickList::Column> offered);

    void fill() override;
    /// <summary>Lists what is given.</summary>
    void showGiven();
    /// <summary>Another number or line is given: says what it comes to.</summary>
    virtual void showCount() {}
    /// <summary>Shows the picked line's number, and enables what can be done with it.</summary>
    virtual void showLine();

    MissionStock _stock;
    ForceEdit _edit;
    PickList _lines;

private:
    void add();
    void remove();
    void setNumber(const std::string& typed);

    std::vector<ForceThing> _things;
    std::span<const PickList::Column> _givenColumns;
    std::span<const PickList::Column> _offeredColumns;
    PickList _thingList;
    NumberField _number;
};

/// <summary>
/// Mission > Starting Force of a solo mission: the units, pilots and parts its player starts with, how many of each and a
/// unit's equipment.
/// </summary>
class StartingForceBox final : public ThingsBox
{
public:
    /// <summary>The force <paramref name="force"/>; a unit's equipment is shown by <paramref name="run"/>.</summary>
    StartingForceBox(const MCMissionForce& force, BoxRunner run);

    const char* file() const override { return "starting-force.rml"; }
    void act(const UiAct& act) override;
    void accept() override;

    /// <summary>The force, once accepted.</summary>
    const MCMissionForce& force() const { return _edit.force(); }

private:
    /// <summary>Says how many units the force has and what's wrong.</summary>
    void showCount() override;
    void showLine() override;
    void editEquipment();

    BoxRunner _run;
};

/// <summary>The parts that a solo mission's player gets for capturing a building, and how many of each.</summary>
class SalvageBox final : public ThingsBox
{
public:
    /// <summary>The salvage <paramref name="salvage"/> of a building of <paramref name="type"/>.</summary>
    SalvageBox(std::string type, const std::vector<MCNamedCount>& salvage);

    const char* file() const override { return "salvage.rml"; }

    /// <summary>The salvage, once accepted.</summary>
    const std::vector<MCNamedCount>& salvage() const { return _edit.force().Parts; }

private:
    void fill() override;

    std::string _type;
};

/// <summary>
/// Mission > Shop of a solo mission: which shop its player's starts with, and how many of each unit, pilot and part it has
/// for sale, with a search. A line changed says what it was.
/// </summary>
class ShopBox final : public FormBox
{
public:
    /// <summary>The shop <paramref name="shop"/> of a mission whose technology base's is <paramref name="base"/>.</summary>
    ShopBox(const MCMissionShop& shop, MCShopStart base);

    const char* file() const override { return "shop.rml"; }
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    void accept() override;
    void enter() override;
    void update() override { _things.update(); }

    /// <summary>The shop, once accepted.</summary>
    const MCMissionShop& shop() const { return _edit.shop(); }

private:
    void fill() override;
    void showThings();
    /// <summary>Shows how many of the lines picked are for sale; no choice when they differ.</summary>
    void showPicked();
    /// <summary>Sells <paramref name="count"/> of each line picked.</summary>
    void sellPicked(int32_t count);
    void takeChoice(const std::string& value);

    MissionStock _stock;
    ShopEdit _edit;
    PickList _things;
    NumberField _number;
    bool _onlyChanged = false;
};
