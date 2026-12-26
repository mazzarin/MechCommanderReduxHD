#pragma once

#include "HeightEdit.h"

/// <summary>
/// The IDD_SET_HEIGHT_DIALOG dialog (Assign a Specific Height): sets the selected vertices to the height typed, at
/// first their average. Apply tries it, OK keeps it as one undoable action, Cancel takes it back.
/// </summary>
/// <remarks>0x68 bytes, virtual table 0x004fc250.</remarks>
class SetHeightDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_SET_HEIGHT_DIALOG
    };

    /// <summary>The dialog for <paramref name="map"/>'s selected vertices (at least one).</summary>
    /// <remarks>0x00423b30.</remarks>
    explicit SetHeightDialog(EditorMap& map, CWnd* pParent = nullptr);

protected:
    /// <summary>Handles WM_INITDIALOG: shows the height.</summary>
    BOOL OnInitDialog() override;
    /// <summary>Sets the selected vertices to the height, puts the tool's action on the undo list and closes.</summary>
    /// <remarks>Virtual table slot 49 (0x00423d00).</remarks>
    void OnOK() override;
    /// <summary>Takes the tool's changes back and closes.</summary>
    /// <remarks>Virtual table slot 50 (0x00423cb0).</remarks>
    void OnCancel() override;

    /// <summary>Handles ON_BN_CLICKED(IDC_APPLY): sets the selected vertices to the height.</summary>
    /// <remarks>0x00423c60. Original behaviour: a height the box refuses applies the last good one.</remarks>
    afx_msg void OnApply();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>
    /// Takes what is typed in the box (0x00423c20: from 0 to 128). One it can't be is said, and the box gets the keys.
    /// </summary>
    /// <returns>Whether it was taken.</returns>
    bool takeHeight();
    /// <summary>Sets the selected vertices to the height and redraws the view.</summary>
    /// <returns>false after a No to losing what refers to an object: the ground is as it was when the box opened.</returns>
    bool applyHeight();

    HeightEdit edit;
};
