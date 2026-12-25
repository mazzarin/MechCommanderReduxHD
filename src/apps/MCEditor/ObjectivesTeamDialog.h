#pragma once

#include <array>

#include "Objective.h"

class EditorMap;
class ObjectiveRowDialog;

/// <summary>
/// The IDD_OBJECTIVES_TEAM_DIALOG dialog: a side's objectives, a row each (<see cref="ObjectiveRowDialog"/>). The view
/// shows it modeless.
/// </summary>
/// <remarks>
/// 0xa4 bytes, virtual table 0x004fcd48. Port-only (Redux HD): eight rows, four at a time (the original has four): a
/// button shows the others.
/// </remarks>
class ObjectivesTeamDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_OBJECTIVES_TEAM_DIALOG
    };

    /// <summary>The objectives a side may have: the dialog's rows.</summary>
    static constexpr size_t MAX_OBJECTIVES = MAX_SIDE_OBJECTIVES;
    /// <summary>The rows it shows at a time.</summary>
    static constexpr size_t ROWS_SHOWN = 4;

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
    /// Titles the dialog with the side's number, makes a row for each of the side's objectives and empty rows after them,
    /// stacked under the heading's line, and centres the dialog.
    /// </summary>
    /// <remarks>
    /// 0x004286b0. EB-127 fixed: the original stores a row for every objective of the side in its four slots, writing
    /// past them when the side has more than four; the port makes no more rows than it has.
    /// </remarks>
    BOOL OnInitDialog() override;
    /// <summary>
    /// Saves each row: a new objective joins the map on this side, one set to "None" leaves it. A refused row keeps the
    /// dialog open (the rows before it are saved). What a row saves marks the document changed.
    /// </summary>
    /// <remarks>0x00428910.</remarks>
    void OnOK() override;

    /// <summary>Port-only (Redux HD): shows the rows that weren't shown.</summary>
    afx_msg void OnOtherRows();
    /// <summary>Shows the rows from <paramref name="row"/>'s four, and the others' numbers on the button.</summary>
    void showRowsWith(size_t row);

    /// <summary>The heading's line, under which the rows go (+0x5c).</summary>
    CStatic headingLine;
    /// <summary>The map (+0x98), and (Redux HD) its document.</summary>
    EditorMap& map;
    CDocument& document;
    /// <summary>The rows (+0x9c).</summary>
    std::array<ObjectiveRowDialog*, MAX_OBJECTIVES> rows = {};
    /// <summary>Side 1's objectives, not side 2's (+0xa0).</summary>
    bool otherSide;
    /// <summary>Whether it is a match map's (+0xa1: whether the rows leave out the unit kinds).</summary>
    bool isMatch;
    /// <summary>The first row shown.</summary>
    size_t firstShown = 0;

    DECLARE_MESSAGE_MAP()
};
