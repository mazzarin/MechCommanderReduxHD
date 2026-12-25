#pragma once

#include "EditorPane.h"
#include "network/MCMapProblems.h"

#include <optional>
#include <vector>

/// <summary>
/// The Problems pane: what is wrong with the map, a line each, with a circled cross for what stops a save and a triangle
/// for a warning. A line picked selects the piece it's about and centres the map on it.
/// </summary>
/// <remarks>
/// Port-only (Redux HD): 1998's editor told of problems only at a save, one at a time. The frame keeps the list as the
/// map is (MainFrame::checkProblems).
/// </remarks>
class ProblemsPane : public EditorPane
{
public:
    /// <summary>Lists <paramref name="problems"/>; the line picked stays picked while its problem lasts.</summary>
    void setProblems(std::vector<MCMapProblem> problems);
    /// <summary>The theme's colours changed.</summary>
    void themeChanged();
    /// <summary>Whether the last layout kept had the pane, which otherwise starts closed.</summary>
    bool isPlaceKept() const { return _placeKept; }

    /// <summary>Restores where the pane was.</summary>
    BOOL LoadState(LPCTSTR lpszProfileName = nullptr, int nIndex = -1, UINT uiID = static_cast<UINT>(-1)) override;
    /// <summary>Keeps the list's keys from the frame's shortcuts.</summary>
    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    /// <summary>Handles ON_WM_CREATE(): the list.</summary>
    afx_msg int OnCreate(LPCREATESTRUCT lpCreateStruct);
    /// <summary>Handles ON_WM_PAINT(): the empty list's text.</summary>
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT nType, int cx, int cy);
    /// <summary>Gives the keys to the list.</summary>
    afx_msg void OnSetFocus(CWnd* pOldWnd);
    /// <summary>Handle the list's drawing: its ground and its lines.</summary>
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    afx_msg void OnMeasureItem(int nIDCtl, LPMEASUREITEMSTRUCT lpMeasureItemStruct);
    afx_msg void OnDrawItem(int nIDCtl, LPDRAWITEMSTRUCT lpDrawItemStruct);
    /// <summary>Handles a line picked with the mouse or the arrows: shows its piece.</summary>
    afx_msg void OnProblemPicked();

    DECLARE_MESSAGE_MAP()

private:
    std::vector<MCMapProblem> _problems;
    CListBox _list;
    /// <summary>The list's ground, in the theme's colour.</summary>
    CBrush _ground;
    bool _placeKept = false;
};
