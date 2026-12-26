#include "stdafx.h"
#include "NewMapDialog.h"
#include "resource.h"

NewMapDialog::NewMapDialog(CWnd* pParent) : CDialog(IDD, pParent)
{
}

BEGIN_MESSAGE_MAP(NewMapDialog, CDialog)
ON_WM_HSCROLL()
ON_BN_CLICKED(IDC_PORT_ARTHUR, &NewMapDialog::OnPortArthur)
ON_BN_CLICKED(IDC_CERMAK, &NewMapDialog::OnCermak)
END_MESSAGE_MAP()

void NewMapDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_HILL_COVERAGE, _hillSlider);
    DDX_Control(pDX, IDC_FOREST_COVERAGE, _forestSlider);
    DDX_Control(pDX, IDC_WATER_COVERAGE, _waterSlider);
    DDX_Radio(pDX, IDC_MAP_SIZE_120, model.size);
    DDX_Radio(pDX, IDC_PORT_ARTHUR, model.locale);
    DDX_Radio(pDX, IDC_GRASS, model.ground);
}

BOOL NewMapDialog::OnInitDialog()
{
    CDialog::OnInitDialog();

    for (CSliderCtrl* slider : {&_waterSlider, &_forestSlider, &_hillSlider})
    {
        slider->SetRange(0, NewMapModel::MAX_COVERAGE, FALSE);
    }

    return TRUE;
}

void NewMapDialog::showCoverages()
{
    const auto show = [this](CSliderCtrl& slider, NewMapModel::Cover cover)
    {
        // The one being dragged is there already, and is left alone.
        if (const int percent = model.coverage(cover); slider.GetPos() != percent)
        {
            slider.SetPos(percent);
        }
    };

    show(_waterSlider, NewMapModel::Cover::Water);
    show(_forestSlider, NewMapModel::Cover::Forest);
    show(_hillSlider, NewMapModel::Cover::Hills);
}

void NewMapDialog::OnHScroll(UINT nSBCode, UINT nPos, CScrollBar* pScrollBar)
{
    const HWND moved = pScrollBar->GetSafeHwnd();
    const NewMapModel::Cover cover = moved == _waterSlider.m_hWnd    ? NewMapModel::Cover::Water
                                     : moved == _forestSlider.m_hWnd ? NewMapModel::Cover::Forest
                                                                     : NewMapModel::Cover::Hills;
    model.setCoverage(cover, static_cast<int32_t>(::SendMessage(moved, TBM_GETPOS, 0, 0)));
    showCoverages();
    CDialog::OnHScroll(nSBCode, nPos, pScrollBar);
}

void NewMapDialog::OnPortArthur()
{
    UpdateData(TRUE);
    GetDlgItem(IDC_GRASS)->SetWindowText("&" + model.groundName(0));
    GetDlgItem(IDC_DIRT)->SetWindowText("&" + model.groundName(1));
}

void NewMapDialog::OnCermak()
{
    OnPortArthur();
}
