#pragma once

#include "UnitSettingsEdit.h"
#include "window/BoxFields.h"
#include "window/FormBox.h"
#include "window/PickList.h"

// Port-only (Redux HD): a unit's settings and orders on the systems without MFC, over UnitSettingsEdit as UnitSettingsDialog
// and the UnitOrdersDialog in it are Windows'.

/// <summary>
/// A 'Mech's or vehicle's alignment, variant, paint scheme, pilot and equipment, when it comes into play, and its orders: the
/// list of them, and the values of the one picked in it.
/// </summary>
class UnitSettingsBox final : public FormBox
{
public:
    /// <summary>The settings of <paramref name="mover"/> on <paramref name="map"/>. Accepted, the unit has them.</summary>
    UnitSettingsBox(WindowBoxHost& host, EditorMap& map, MoverObject& mover);

    const char* file() const override { return "unit-settings.rml"; }
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    /// <summary>Gives the unit its settings, or says what's wrong with them and gives that the keys.</summary>
    void accept() override;
    void update() override { _orders.update(); }

    /// <summary>Whether the map's mission is another, but for what is a step to undo.</summary>
    bool isChanged() const { return _edit.isChanged(); }

private:
    void fill() override;
    void showAlignment();
    void showEntry();
    void showEquipment() { say("equipment", _edit.equipmentText()); }
    /// <summary>Lists the orders, the one shown picked, and enables what can be done with it.</summary>
    void listOrders();
    /// <summary>Shows the values of the order picked, and what ends it.</summary>
    void showOrder();
    void showOrders();
    void showPickedOrder();
    /// <summary>Takes a click on a side, a variant, or when it comes into play.</summary>
    void takeRadio(const UiAct& act);
    void changeAlignment(int32_t choice);
    /// <summary>Takes a click on one of the orders' buttons.</summary>
    /// <returns>Whether it is one.</returns>
    bool takeOrderButton(const UiAct& act);
    /// <summary>Takes <paramref name="change"/>, made in one of the fields told as data.</summary>
    void change(const BoxFieldChange& change);
    void editEquipment();

    WindowBoxHost& _host;
    UnitSettingsEdit _edit;
    PickList _orders;
    BoxFields _fields;
};
