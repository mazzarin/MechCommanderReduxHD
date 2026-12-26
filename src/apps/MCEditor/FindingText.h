#pragma once

#include "FindingTone.h"

/// <summary>
/// Port-only (Redux HD): a line of text of a dialog box that says what is wrong, after its sign, or tells what is so.
/// </summary>
class FindingText : public CStatic
{
public:
    /// <summary>Shows <paramref name="text"/>, on as many lines as there is room for.</summary>
    void show(const CString& text, FindingTone tone);

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    /// <summary>Takes the text without drawing it, as the system's own does at once.</summary>
    afx_msg LRESULT OnSetText(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    FindingTone _tone = FindingTone::Plain;
};
