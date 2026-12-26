#pragma once

#include "MissionForceEdit.h"
#include "MissionStock.h"
#include "window/FormBox.h"
#include "window/NumberField.h"
#include "window/PickList.h"

// Port-only (Redux HD): the boxes of a solo mission's starting force and shop, and of a unit's equipment, on the systems
// without MFC, over MissionForceEdit as StartingForceDialog, ShopDialog and EquipmentDialog are Windows'.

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
/// Mission > Starting Force of a solo mission: the units, pilots and parts its player starts with, how many of each and a
/// unit's equipment, and all there are to add, with a search.
/// </summary>
class StartingForceBox final : public FormBox
{
public:
    /// <summary>The force <paramref name="force"/>; a unit's equipment is shown by <paramref name="run"/>.</summary>
    StartingForceBox(const MCMissionForce& force, BoxRunner run);

    const char* file() const override { return "starting-force.rml"; }
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    void accept() override;
    void enter() override;
    void update() override;

    /// <summary>The force, once accepted.</summary>
    const MCMissionForce& force() const { return _edit.force(); }

private:
    void fill() override;
    /// <summary>Lists the force, and says how many units it has and what's wrong.</summary>
    void showForce();
    void showCount();
    /// <summary>Shows the picked line's number, and enables what can be done with it.</summary>
    void showLine();
    void add();
    void remove();
    void setNumber(const std::string& typed);
    void editEquipment();

    BoxRunner _run;
    MissionStock _stock;
    std::vector<ForceThing> _things;
    ForceEdit _edit;
    PickList _lines;
    PickList _thingList;
    NumberField _number;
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
