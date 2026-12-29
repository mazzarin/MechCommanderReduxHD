#include "stdafx.h"
#include "OpenCampaignDialog.h"

#include "resource.h"

#include <utility>

namespace
{
    constexpr SearchList::Column COLUMNS[] = {{.title = 0, .share = 1}};
}

OpenCampaignDialog::OpenCampaignDialog(std::vector<CampaignDocument::Listing> campaigns, std::optional<size_t> picked,
                                       CWnd* pParent)
    : CDialog(IDD, pParent), _campaigns(std::move(campaigns)), _picked(picked.value_or(0))
{
}

BEGIN_MESSAGE_MAP(OpenCampaignDialog, CDialog)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_CAMPAIGN_LIST, &OpenCampaignDialog::OnCampaignPicked)
ON_NOTIFY(NM_DBLCLK, IDC_CAMPAIGN_LIST, &OpenCampaignDialog::OnCampaignDoubleClicked)
END_MESSAGE_MAP()

void OpenCampaignDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_CAMPAIGN_LIST, _list);
}

BOOL OpenCampaignDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    _list.start(COLUMNS);
    std::vector<SearchList::Line> lines;

    for (const CampaignDocument::Listing& campaign : _campaigns)
    {
        lines.push_back({.key = lines.size(), .texts = {campaign.shown}});
    }

    _list.setLines(std::move(lines));
    _list.pick(_picked);
    GotoDlgCtrl(&_list);
    return FALSE;
}

void OpenCampaignDialog::OnOK()
{
    if (const std::optional<size_t> picked = _list.picked(); picked.has_value())
    {
        _picked = *picked;
        CDialog::OnOK();
    }
}

void OpenCampaignDialog::OnCampaignPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (SearchList::isPickChanged(pNMHDR))
    {
        GetDlgItem(IDOK)->EnableWindow(_list.picked().has_value() ? TRUE : FALSE);
    }

    *pResult = 0;
}

void OpenCampaignDialog::OnCampaignDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    OnOK();
}
