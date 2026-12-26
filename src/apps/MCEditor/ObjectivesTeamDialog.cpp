#include "stdafx.h"
#include "ObjectivesTeamDialog.h"
#include "DialogLayout.h"
#include "EditorMap.h"
#include "Objective.h"
#include "ObjectiveRowDialog.h"
#include "resource.h"

namespace
{
    /// <summary>The sides.</summary>
    inline constexpr int32_t ENEMY_SIDE = 1;
    inline constexpr int32_t PLAYER_SIDE = 2;
}

ObjectivesTeamDialog::ObjectivesTeamDialog(EditorMap& map, CDocument& document, CWnd* pParent, bool otherSide,
                                           bool isMatch)
    : CDialog(IDD, pParent), map(map), document(document), otherSide(otherSide), isMatch(isMatch)
{
}

ObjectivesTeamDialog::~ObjectivesTeamDialog()
{
    for (ObjectiveRowDialog* row : rows)
    {
        delete row;
    }
}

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
    const int32_t side = otherSide ? ENEMY_SIDE : PLAYER_SIDE;
    size_t count = 0;

    for (Objective* objective : map.objectives)
    {
        if (objective->side == side && count < rows.size())
        {
            rows[count] = new ObjectiveRowDialog(objective, otherSide, this, isMatch, count == 0);
            count++;
        }
    }

    for (; count < rows.size(); count++)
    {
        rows[count] = new ObjectiveRowDialog(nullptr, otherSide, this, isMatch, false);
    }

    CRect rect;
    headingLine.GetWindowRect(&rect);
    ScreenToClient(&rect);
    const int32_t gap = DialogLayout::down(*this, DialogLayout::APART_GAP);
    const int top = rect.bottom + gap;
    // Port-only (Redux HD): Tab goes through the rows in turn, then to the buttons.
    const CWnd* before = &headingLine;

    for (size_t i = 0; i < rows.size(); i++)
    {
        ObjectiveRowDialog* const row = rows[i];
        rect.top = i % ROWS_SHOWN == 0 ? top : rect.bottom + gap;
        row->Create(ObjectiveRowDialog::IDD, this);
        row->SetWindowPos(before, rect.left, rect.top, 0, 0, SWP_NOSIZE);
        before = row;
        row->GetWindowRect(&rect);
        ScreenToClient(&rect);
    }

    showRowsWith(0);
    ShowWindow(SW_SHOW);
    CenterWindow();
    // Not the button for the other rows, which Enter would then press rather than OK.
    rows.front()->GetDlgItem(IDC_OBJECTIVE_KIND)->SetFocus();
    return FALSE;
}

void ObjectivesTeamDialog::OnOtherRows()
{
    showRowsWith((firstShown + ROWS_SHOWN) % rows.size());
}

void ObjectivesTeamDialog::showRowsWith(size_t row)
{
    static_assert(MAX_OBJECTIVES == 2 * ROWS_SHOWN, "the button shows the other half");
    firstShown = row - row % ROWS_SHOWN;

    for (size_t i = 0; i < rows.size(); i++)
    {
        rows[i]->ShowWindow(i / ROWS_SHOWN == firstShown / ROWS_SHOWN ? SW_SHOW : SW_HIDE);
    }

    const size_t others = (firstShown + ROWS_SHOWN) % rows.size();
    CString text;
    text.Format(IDS_OBJECTIVES_D_TO_D, static_cast<int>(others + 1), static_cast<int>(others + ROWS_SHOWN));
    SetDlgItemText(IDC_OBJECTIVES_PAGE, text);
}

void ObjectivesTeamDialog::OnOK()
{
    for (size_t i = 0; i < rows.size(); i++)
    {
        ObjectiveRowDialog* const row = rows[i];
        Objective* objective = nullptr;
        bool added = false;
        bool removed = false;
        const int32_t result = row->save(objective, added, removed, map);

        if (result == 0)
        {
            showRowsWith(i);
            return;
        }

        if (result == 2)
        {
            // EB-155 fixed: the original marks the mission changed as the dialog opens, so a look at it asked to save.
            document.SetModifiedFlag(TRUE);

            if (added)
            {
                objective->side = otherSide ? ENEMY_SIDE : PLAYER_SIDE;
                map.addObjective(objective);
            }
            else if (removed)
            {
                map.removeObjective(objective);
            }
        }
    }

    CDialog::OnOK();
}
