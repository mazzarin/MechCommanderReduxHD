#pragma once

#include "BuildingSettingsEdit.h"
#include "resource.h"

/// <summary>
/// Port-only (Redux HD): the IDD_BUILDING_SETTINGS_DIALOG box, of a building's right click: the name that a player reads,
/// the animation it starts with and the salvage it gives. What its type hasn't is grey (<see cref="BuildingSettingsEdit"/>).
/// </summary>
class BuildingSettingsDialog : public CDialog
{
public:
    enum
    {
        IDD = IDD_BUILDING_SETTINGS_DIALOG
    };

    /// <summary>The settings of <paramref name="building"/> on <paramref name="map"/>, which OK changes.</summary>
    BuildingSettingsDialog(EditorMap& map, EditorObject& building, CWnd* pParent);

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    void OnOK() override;

    /// <summary>Another name is typed: the list shows whether it's one of the game's.</summary>
    afx_msg void OnNameChanged();
    /// <summary>A name of the game's is chosen: it's the building's.</summary>
    afx_msg void OnGameNamePicked();
    /// <summary>Opens the box of its salvage.</summary>
    afx_msg void OnSalvage();

private:
    BuildingSettingsEdit _edit;
    CComboBox _gameNameList;
    CComboBox _animationList;

    DECLARE_MESSAGE_MAP()
};
