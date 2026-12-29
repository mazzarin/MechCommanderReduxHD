#pragma once

#include "NewMapModel.h"

/// <summary>
/// A new map's settings: the locale (Port Arthur, or Cermak with the GTiles terrain set), the base terrain, and the
/// water, forest and hill coverage in percent (water and forest, and water and hills, add up to at most 100).
/// </summary>
class NewMapDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_NEW_MAP_DIALOG
    };

    /// <summary>Creates the dialog: Port Arthur, grass, no coverage.</summary>
    /// <remarks>0x00424990.</remarks>
    explicit NewMapDialog(CWnd* pParent = nullptr);

    /// <summary>
    /// What it asks for (+0x110 to +0x124). Port-only (Redux HD): with the map's size; 1998's box had no control for it.
    /// </summary>
    NewMapModel model;
    /// <summary>Not used (+0x128).</summary>
    CString name;

protected:
    /// <summary>Binds the sliders, the locale and the terrain.</summary>
    /// <remarks>0x00424ae0.</remarks>
    void DoDataExchange(CDataExchange* pDX) override;
    /// <summary>
    /// Titles the window with the editor's name (string 0), takes its caption bar away and gives the sliders 0-100.
    /// </summary>
    /// <remarks>0x00424c20.</remarks>
    BOOL OnInitDialog() override;
    /// <summary>Keeps water and forest, and water and hills, at most 100 together, moving the other slider.</summary>
    afx_msg void OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);

    /// <summary>Names the terrain buttons for the locale chosen: grass and dirt, or sand and ash.</summary>
    afx_msg void OnPortArthur();

    /// <summary>The same as <see cref="OnPortArthur"/>.</summary>
    afx_msg void OnCermak();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>Shows how much of each there is in the sliders.</summary>
    void showCoverages();

    /// <summary>The hill coverage slider (+0x5c).</summary>
    CSliderCtrl _hillSlider;
    /// <summary>The forest coverage slider (+0x98).</summary>
    CSliderCtrl _forestSlider;
    /// <summary>The water coverage slider (+0xd4).</summary>
    CSliderCtrl _waterSlider;
};
