#pragma once

#include "CampaignWrite.h"

/// <summary>
/// Port-only (Redux HD): shown while a campaign's distribution file is written (CampaignWrite.h): the step it's on and how
/// far it is. Cancel stops it after that step. It ends with IDOK once the file is there.
/// </summary>
class CampaignWriteDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_CAMPAIGN_WRITE_DIALOG
    };

    /// <summary>Writes what <see cref="CampaignWrite"/>'s constructor is given, from when it's made.</summary>
    CampaignWriteDialog(std::string name, std::vector<std::string> toBuild, MapPackAsked asked,
                        std::filesystem::path to, CWnd* pParent);

    /// <summary>Why the file wasn't written; empty when it was cancelled.</summary>
    const CString& why() const { return _write.why(); }

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    /// <summary>Enter leaves it as it is: it closes by itself.</summary>
    void OnOK() override {}
    void OnCancel() override;

    afx_msg void OnTimer(UINT_PTR nIDEvent);

    DECLARE_MESSAGE_MAP()

private:
    void showStep();

    CampaignWrite _write;
    CProgressCtrl _part;
};
