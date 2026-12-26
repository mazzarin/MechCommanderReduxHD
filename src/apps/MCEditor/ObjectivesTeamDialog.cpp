#include "stdafx.h"
#include "ObjectivesTeamDialog.h"
#include "DialogLayout.h"
#include "ObjectiveRowDialog.h"
#include "resource.h"

ObjectivesTeamDialog::ObjectivesTeamDialog(EditorMap& map, CDocument& document, CWnd* pParent, bool otherSide,
                                           bool isMatch)
    : CDialog(IDD, pParent)
    , map(map)
    , document(document)
    , side(map, otherSide ? SideObjectivesEdit::TEAM_2 : SideObjectivesEdit::TEAM_1)
    , otherSide(otherSide)
    , isMatch(isMatch)
{
}

ObjectivesTeamDialog::~ObjectivesTeamDialog() = default;

BEGIN_MESSAGE_MAP(ObjectivesTeamDialog, CDialog)
ON_BN_CLICKED(IDC_OBJECTIVES_PAGE, &ObjectivesTeamDialog::OnOtherRows)
END_MESSAGE_MAP()

void ObjectivesTeamDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_OBJECTIVE, headingLine);
}

BOOL ObjectivesTeamDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    CString title;
    GetWindowText(title);
    title += otherSide ? " 2" : " 1";
    SetWindowText(title);
    CRect rect;
    headingLine.GetWindowRect(&rect);
    ScreenToClient(&rect);
    const int32_t gap = DialogLayout::down(*this, DialogLayout::APART_GAP);
    const int top = rect.bottom + gap;
    // Port-only (Redux HD): Tab goes through the rows in turn, then to the buttons.
    const CWnd* before = &headingLine;

    for (size_t i = 0; i < side.count(); i++)
    {
        ObjectiveRowDialog& row = *rows.emplace_back(std::make_unique<ObjectiveRowDialog>(side.row(i), this, isMatch));
        rect.top = i % SideObjectivesEdit::ROWS_SHOWN == 0 ? top : rect.bottom + gap;
        row.Create(ObjectiveRowDialog::IDD, this);
        row.SetWindowPos(before, rect.left, rect.top, 0, 0, SWP_NOSIZE);
        before = &row;
        row.GetWindowRect(&rect);
        ScreenToClient(&rect);
    }

    showRows();
    ShowWindow(SW_SHOW);
    CenterWindow();
    // Not the button for the other rows, which Enter would then press rather than OK.
    rows.front()->GetDlgItem(IDC_OBJECTIVE_KIND)->SetFocus();
    return FALSE;
}

void ObjectivesTeamDialog::OnOtherRows()
{
    side.showOtherRows();
    showRows();
}

void ObjectivesTeamDialog::showRows()
{
    for (size_t i = 0; i < rows.size(); i++)
    {
        rows[i]->ShowWindow(side.isShown(i) ? SW_SHOW : SW_HIDE);
    }

    SetDlgItemText(IDC_OBJECTIVES_PAGE, side.otherRowsText());
}

void ObjectivesTeamDialog::OnOK()
{
    // Port: all of them first, so that the map keeps the ones it has when one is refused. The original saves the rows before
    // it, which Cancel doesn't bring back, and (EB-166 fixed) OK pressed again added one of them twice.
    for (size_t i = 0; i < rows.size(); i++)
    {
        if (!rows[i]->take(map))
        {
            side.showRowsWith(i);
            showRows();
            return;
        }
    }

    // EB-155 fixed: the original marks the mission changed as the dialog opens, so a look at it asked to save.
    if (side.put())
    {
        document.SetModifiedFlag(TRUE);
    }

    CDialog::OnOK();
}
