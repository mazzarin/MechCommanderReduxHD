#pragma once

#include "DropZoneSettingsEdit.h"
#include "resource.h"

/// <summary>
/// Port-only (Redux HD): the IDD_DROP_ZONE_SETTINGS_DIALOG box, of a drop zone's right click: the ways the units of the drop
/// zones selected face, and their squares go (<see cref="DropZoneSettingsEdit"/>).
/// </summary>
class DropZoneSettingsDialog : public CDialog
{
public:
    enum
    {
        IDD = IDD_DROP_ZONE_SETTINGS_DIALOG
    };

    /// <summary>The settings of the drop zones selected on <paramref name="map"/>, which OK changes.</summary>
    DropZoneSettingsDialog(EditorMap& map, CWnd* pParent);

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    void OnOK() override;

private:
    DropZoneSettingsEdit _edit;
    CComboBox _facingList;
    CComboBox _squareList;
};
