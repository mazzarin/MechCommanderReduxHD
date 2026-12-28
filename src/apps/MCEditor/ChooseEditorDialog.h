#pragma once

#include "Thumbnail.h"

class MissionRecordSet;

/// <summary>
/// The first dialog of a new document: the solo or the multiplayer mission editor, or a campaign (Redux HD). It ends with
/// the button's id (<see cref="EDITOR_SOLO"/>, <see cref="EDITOR_MULTIPLAYER"/>, <see cref="EDITOR_CAMPAIGN"/>) or
/// IDCANCEL.
/// </summary>
class ChooseEditorDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_CHOOSE_EDITOR_DIALOG
    };

    /// <summary>The dialog's results; the missions' are also the views' types for <c>DreditorApp::SwitchView</c>.</summary>
    enum EditorChoice
    {
        EDITOR_SOLO = 0x72,
        EDITOR_MULTIPLAYER = 0x73,
        EDITOR_CAMPAIGN = 0x74,
    };

    /// <summary>Creates the dialog over the open mission recordset <paramref name="missions"/>.</summary>
    /// <remarks>0x0042bec0.</remarks>
    explicit ChooseEditorDialog(MissionRecordSet* missions, CWnd* pParent = nullptr);

    /// <summary>Titles the window with the editor's name (string 0).</summary>
    /// <remarks>0x0042bf60.</remarks>
    BOOL OnInitDialog() override;

protected:
    /// <summary>Handles ON_WM_DRAWITEM(): draws the editor's name over the buttons, at the screen's scale.</summary>
    afx_msg void OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct);

    /// <summary>Ends the dialog with <see cref="EDITOR_MULTIPLAYER"/>.</summary>
    afx_msg void OnMultiplayerMissionEditor();

    /// <summary>Ends the dialog with <see cref="EDITOR_SOLO"/>.</summary>
    afx_msg void OnSoloMissionEditor();

    /// <summary>Port-only (Redux HD): ends the dialog with <see cref="EDITOR_CAMPAIGN"/>.</summary>
    afx_msg void OnCampaignEditor();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>
    /// Gives the name the height its picture has at its width, and closes the dialog up under it: at larger scales the
    /// letters, and a dialog's measures with them, grow taller than they grow wide.
    /// </summary>
    void fitBanner();

    /// <summary>Not used; constructed -1 (+0x5c).</summary>
    int32_t _unused = -1;
    /// <summary>The mission recordset the caller opened (+0x60); the dialog doesn't use it.</summary>
    MissionRecordSet* _missions = nullptr;
    /// <summary>The editor's name as drawn for it.</summary>
    Thumbnail _banner;
};
