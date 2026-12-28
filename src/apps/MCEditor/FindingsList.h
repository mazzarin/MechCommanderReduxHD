#pragma once

#include <vector>

#include "FindingTone.h"

/// <summary>
/// Port-only (Redux HD): a dialog box's list of what is wrong, each a sentence or two on as many lines as it needs, after
/// its sign. Its template has it LBS_OWNERDRAWVARIABLE and LBS_HASSTRINGS. The box hears LBN_SELCHANGE when one is picked.
/// </summary>
class FindingsList : public CListBox
{
public:
    struct Finding
    {
        FindingTone tone = FindingTone::Warning;
        CString text;

        bool operator==(const Finding&) const = default;
    };

    /// <summary>Lists <paramref name="findings"/>; the same ones stay where they're scrolled to.</summary>
    void show(std::vector<Finding> findings);

    void MeasureItem(LPMEASUREITEMSTRUCT lpMeasureItemStruct) override;
    void DrawItem(LPDRAWITEMSTRUCT lpDrawItemStruct) override;

protected:
    /// <summary>Another width takes other lines.</summary>
    afx_msg void OnSize(UINT nType, int cx, int cy);

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>The height of <paramref name="text"/> with the space around it, in a list this wide.</summary>
    int heightOf(const CString& text);

    std::vector<Finding> _findings;
};
