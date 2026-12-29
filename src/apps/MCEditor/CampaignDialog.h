#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "CampaignDocument.h"
#include "FindingsList.h"
#include "SearchList.h"

class DreditorDoc;

/// <summary>
/// Port-only (Redux HD): File > Campaign: a campaign's name and summary, its missions in their operations beside the solo
/// missions there are to add, and what's to put right; its Save and its distribution file. Its workings are
/// <see cref="CampaignDocument"/>'s; the other systems' box is window/CampaignBox.h. It ends with IDOK for the editor to
/// open a mission of it.
/// </summary>
class CampaignDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_CAMPAIGN_DIALOG
    };

    /// <summary>
    /// One in <paramref name="document"/>'s game with campaign <paramref name="open"/>, the one shown the last time, or a new
    /// one.
    /// </summary>
    CampaignDialog(DreditorDoc& document, const std::string& open, CWnd* pParent);

    /// <summary>The files' name of the campaign it closed on; empty for one not saved.</summary>
    const std::string& name() const { return _campaign.name(); }
    /// <summary>Once ended with IDOK: the mission to open; none when that's the one that's open.</summary>
    const std::optional<MapListing>& toOpen() const { return _toOpen; }

    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    /// <summary>Save: the box stays.</summary>
    void OnOK() override;
    /// <summary>Closes the box, having asked when there are changes.</summary>
    void OnCancel() override;

    afx_msg void OnNameChanged();
    afx_msg void OnSummaryChanged();
    afx_msg void OnOperationNameChanged();
    afx_msg void OnNew();
    afx_msg void OnOpen();
    afx_msg void OnLinePicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>A click under the lines leaves the one shown picked.</summary>
    afx_msg void OnLinesClicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLineDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>The Delete key removes the line.</summary>
    afx_msg void OnLineKey(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnOtherPicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnOtherDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnSearchChanged();
    afx_msg void OnAdd();
    afx_msg void OnRemove();
    afx_msg void OnUp();
    afx_msg void OnDown();
    afx_msg void OnNewOperation();
    afx_msg void OnOpenMission();
    /// <summary>Picks the mission a finding is about.</summary>
    afx_msg void OnFindingPicked();
    afx_msg void OnWrite();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>Shows another campaign.</summary>
    void showCampaign();
    /// <summary>Lists the campaign's lines and the missions there are to add.</summary>
    void showMissions();
    /// <summary>Picks the campaign's line in the list, and shows its operation's name.</summary>
    void showPicked();
    /// <summary>Lists what's found, and enables what can be done.</summary>
    void showState();
    /// <summary>After a change of the missions.</summary>
    void missionsChanged();
    void move(CampaignEdit::Way way);
    /// <summary>What's typed in <paramref name="field"/>, in UTF-8.</summary>
    std::string typedIn(int field) const;

    DreditorDoc& _document;
    CampaignDocument _campaign;
    std::vector<std::string> _others;
    std::optional<MapListing> _toOpen;

    CImageList _signs;
    SearchList _lines;
    SearchList _otherList;
    FindingsList _findings;
    /// <summary>Whether the program is changing the controls.</summary>
    bool _isShowing = false;
};
