#pragma once

#include <memory>
#include <vector>

#include "ObjectiveEdit.h"
#include "ObjectiveRowsLayout.h"

class ObjectiveRowDialog;

/// <summary>
/// The IDD_OBJECTIVES_TEAM_DIALOG dialog: a side's objectives, a row each (<see cref="ObjectiveRowDialog"/>). The view
/// shows it modeless.
/// </summary>
/// <remarks>
/// 0xa4 bytes, virtual table 0x004fcd48. Port-only (Redux HD): eight rows, four at a time (the original has four): a
/// button shows the others. What it edits is a <see cref="SideObjectivesEdit"/>, which the other systems' box shares. It's
/// as high as its rows need, and they scroll where the screen is too small for that (<see cref="ObjectiveRowsLayout"/>).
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

    /// <summary>
    /// Port-only (Redux HD): the wheel scrolls the rows, whatever it's over, and what a key gives the keys to comes into
    /// view.
    /// </summary>
    BOOL PreTranslateMessage(MSG* pMsg) override;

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
    /// <summary>
    /// Port-only (Redux HD): gives each row the height it needs and the box that of its rows. It grows and shrinks at its
    /// foot, and goes up only where the screen ends. Nothing moves while the heights and the screen are the same.
    /// </summary>
    void placeRows();
    /// <summary>Port-only (Redux HD): puts the rows where they're scrolled to, each cut at the ends of what shows.</summary>
    void showScroll();
    /// <summary>Port-only (Redux HD): scrolls the rows by <paramref name="scroll"/> from their first, or as far as they go.</summary>
    void scrollTo(int32_t scroll);
    /// <summary>Port-only (Redux HD): brings <paramref name="part"/> of the rows, in the box's client area, into view.</summary>
    void scrollToShow(CRect part);
    /// <summary>Port-only (Redux HD): the most of the rows that the screen the box is on has room for.</summary>
    int32_t mostShown() const;
    /// <summary>Port-only (Redux HD): the height of the buttons under the rows, with the ground under those.</summary>
    int32_t footHeight() const;
    /// <summary>Port-only (Redux HD): the part of that screen without the task bar.</summary>
    CRect screenArea() const;

    afx_msg void OnVScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar);
    /// <summary>The maker let go of the box, which may be on another screen now.</summary>
    afx_msg void OnExitSizeMove();
    /// <summary>Brings the control that has the keys into view.</summary>
    afx_msg LRESULT OnShowFocus(WPARAM wParam, LPARAM lParam);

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

    // Port-only (Redux HD): the rows' places.

    CScrollBar _scrollBar;
    /// <summary>The top of the first row, in the client area.</summary>
    int32_t _rowsTop = 0;
    /// <summary>The shown rows' heights and the room for them that <see cref="_layout"/> is for.</summary>
    std::vector<int32_t> _heights;
    int32_t _most = 0;
    ObjectiveRowsLayout::Rows _layout;
    int32_t _scroll = 0;

    DECLARE_MESSAGE_MAP()
};
