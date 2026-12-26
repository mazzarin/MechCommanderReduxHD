#pragma once

#include "MissionSettingsEdit.h"

/// <summary>
/// The IDD_SETTINGS_PLAYER_DIALOG dialog: a side's fire support, resource points, drop weight, time limit and
/// technology base, and its briefing (<see cref="PlayerBriefingDialog"/>).
/// </summary>
/// <remarks>
/// 0x270 bytes, virtual table 0x004fd7b0. The original's has the values and their boxes itself; the port's are
/// <see cref="SettingsEdit"/>'s, which the editor's window without MFC shares.
/// </remarks>
class SettingsPlayerDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_SETTINGS_PLAYER_DIALOG
    };

    /// <summary>
    /// The settings and briefing of <paramref name="map"/>'s player, or of a match map's team 1, or its team 2 when
    /// <paramref name="isTeam2"/>.
    /// </summary>
    /// <remarks>0x0042d9e0.</remarks>
    SettingsPlayerDialog(EditorMap& map, bool isTeam2, CWnd* pParent);

    /// <summary>
    /// Port-only (Redux HD): whether the briefing was changed: its own OK keeps it, also when this dialog is cancelled.
    /// </summary>
    bool isBriefingChanged() const { return briefingChanged; }

protected:
    /// <summary>Shows the values, hides what the side doesn't have, titles the dialog and limits the boxes' lengths.</summary>
    /// <remarks>
    /// 0x0042dec0. Port: the original also refuses a time limit of 1 or 2 minutes as the dialog opens, which closes it
    /// again; OK alone does here.
    /// </remarks>
    BOOL OnInitDialog() override;
    /// <summary>Puts the values on the map (the time limit in seconds), once every one can be.</summary>
    /// <remarks>0x0042de10.</remarks>
    void OnOK() override;

    /// <summary>Handles ON_BN_CLICKED(IDC_PLAYER_BRIEFING): edits the briefing, kept when OK is pressed.</summary>
    /// <remarks>0x0042e0b0.</remarks>
    afx_msg void OnPlayerBriefing();

    /// <summary>
    /// Port-only (Redux HD): moves the buttons up into the last row's place, a match map having nothing in it.
    /// </summary>
    void closeLastRow();

    /// <summary>The map and its side.</summary>
    EditorMap& map;
    bool isTeam2;
    /// <summary>The values being edited.</summary>
    SettingsEdit edit;
    /// <summary>The briefing's dialog was left with OK; not in the original's layout.</summary>
    bool briefingChanged = false;

    DECLARE_MESSAGE_MAP()
};
