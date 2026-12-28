#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "CampaignDocument.h"
#include "SearchList.h"

/// <summary>Port-only (Redux HD): the Campaign box's Open: the campaigns there are, and the one to open.</summary>
class OpenCampaignDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_OPEN_CAMPAIGN_DIALOG
    };

    /// <summary>One of <paramref name="campaigns"/>, not empty, with <paramref name="picked"/> picked, or the first.</summary>
    OpenCampaignDialog(std::vector<CampaignDocument::Listing> campaigns, std::optional<size_t> picked, CWnd* pParent);

    /// <summary>The one chosen, by its files' name, once OK closed it.</summary>
    const std::string& chosen() const { return _campaigns[_picked].name; }

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    void OnOK() override;

    afx_msg void OnCampaignPicked(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnCampaignDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);

    DECLARE_MESSAGE_MAP()

private:
    std::vector<CampaignDocument::Listing> _campaigns;
    size_t _picked;
    SearchList _list;
};
