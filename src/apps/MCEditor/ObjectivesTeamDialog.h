#pragma once

#include <memory>
#include <vector>

#include "ObjectiveEdit.h"

class ObjectiveRowDialog;

/// <summary>
/// The IDD_OBJECTIVES_TEAM_DIALOG dialog: a side's objectives, a row each (<see cref="ObjectiveRowDialog"/>). The view
/// shows it modeless.
/// </summary>
/// <remarks>
/// 0xa4 bytes, virtual table 0x004fcd48. Port-only (Redux HD): eight rows, four at a time (the original has four): a
/// button shows the others. What it edits is a <see cref="SideObjectivesEdit"/>, which the other systems' box shares.
/// </remarks>
class ObjectivesTeamDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_OBJECTIVES_TEAM_DIALOG
    };

    /// <summary>The objectives of side 1 on <paramref name="map"/> when <paramref name="otherSide"/>, else of side 2.</summary>
    /// <param name="isMatch">It is a match map's.</param>
    /// <remarks>0x00428540.</remarks>
    ObjectivesTeamDialog(EditorMap& map, CDocument& document, CWnd* pParent, bool otherSide, bool isMatch);
    /// <summary>Deletes the rows.</summary>
    /// <remarks>0x00428600.</remarks>
    ~ObjectivesTeamDialog() override;

protected:
    /// <remarks>0x00428690.</remarks>
    void DoDataExchange(CDataExchange* pDX) override;
    /// <summary>
    /// Titles the dialog with the side's number, makes the rows' windows, stacked under the heading's line, and centres the
    /// dialog.
    /// </summary>
    /// <remarks>0x004286b0.</remarks>
    BOOL OnInitDialog() override;
    /// <summary>
    /// Saves the rows: a new objective joins the map on this side, one set to "None" leaves it. A refused row keeps the
    /// dialog open, and the map as it was. What is changed marks the document changed.
    /// </summary>
    /// <remarks>0x00428910.</remarks>
    void OnOK() override;

    /// <summary>Port-only (Redux HD): shows the rows that weren't shown.</summary>
    afx_msg void OnOtherRows();
    /// <summary>Shows the four rows there are now, and the others' numbers on the button.</summary>
    void showRows();

    /// <summary>The heading's line, under which the rows go (+0x5c).</summary>
    CStatic headingLine;
    /// <summary>The map (+0x98), and (Redux HD) its document.</summary>
    EditorMap& map;
    CDocument& document;
    /// <summary>The side's objectives, and the rows' windows (+0x9c).</summary>
    SideObjectivesEdit side;
    std::vector<std::unique_ptr<ObjectiveRowDialog>> rows;
    /// <summary>Side 1's objectives, not side 2's (+0xa0).</summary>
    bool otherSide;
    /// <summary>Whether it is a match map's (+0xa1: whether the rows leave out the unit kinds).</summary>
    bool isMatch;

    DECLARE_MESSAGE_MAP()
};
