#pragma once

#include <span>
#include <vector>

/// <summary>
/// The editor's status bar. Its first pane counts the map's problems beside a warning triangle, and a click on it shows
/// them (it sends the frame <c>ID_INDICATOR_PROBLEMS</c>); there is nothing there without any.
/// </summary>
/// <remarks>Port-only (Redux HD).</remarks>
class EditorStatusBar : public CMFCStatusBar
{
public:
    /// <summary>
    /// Takes the panes of <paramref name="indicators"/>, the problems' first and then the menu prompt's
    /// (<c>ID_SEPARATOR</c>), which stretches.
    /// </summary>
    bool setPanes(std::span<const UINT> indicators);
    /// <summary>
    /// Shows <paramref name="text"/> in pane <paramref name="pane"/>, which grows to fit it. It never shrinks, so that
    /// the panes don't move back and forth with the pointer's place.
    /// </summary>
    void showText(int pane, const CString& text);
    /// <summary>Shows <paramref name="count"/> ("3 problems"), or nothing when it's empty.</summary>
    void setProblemCount(const CString& count);

protected:
    /// <summary>Draws the problems' pane with its triangle; the others are MFC's.</summary>
    void OnDrawPane(CDC* pDC, CMFCStatusBarPaneInfo* pPane) override;
    /// <summary>Handles ON_WM_LBUTTONDOWN(): a click on the problems' pane.</summary>
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>The widest text each pane has shown, in pixels.</summary>
    std::vector<int> _textWidths;
};

/// <summary>Shows <paramref name="text"/> in the main window's status bar; nothing without one.</summary>
void showStatus(const char* text);
/// <summary>Shows what the status bar says when nothing goes on.</summary>
void showIdleStatus();
