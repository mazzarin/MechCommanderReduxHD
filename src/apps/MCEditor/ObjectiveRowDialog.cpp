#include "stdafx.h"
#include "ObjectiveRowDialog.h"
#include "DialogLayout.h"
#include "ObjectiveMoreDialog.h"
#include "ParameterFields.h"
#include "resource.h"

namespace
{
    /// <summary>The caption of the dialogs' message boxes ("MCEditor").</summary>
    inline constexpr UINT MESSAGE_CAPTION = IDS_MCEDITOR;
    /// <summary>A field's style: shown, or hidden until the target before it is set.</summary>
    inline constexpr DWORD SHOWN_FIELD = WS_CHILD | WS_VISIBLE;
    inline constexpr DWORD HIDDEN_FIELD = WS_CHILD;
}

ObjectiveRowDialog::ObjectiveRowDialog(ObjectiveRowEdit& row, CWnd* pParent, bool isMatch)
    : CDialog(IDD, pParent), row(row), isMatch(isMatch)
{
    readRow();
}

ObjectiveRowDialog::~ObjectiveRowDialog() = default;

void ObjectiveRowDialog::readRow()
{
    description = row.description;
    marker = row.hasMarker ? 1 : 0;
    completePrevious = row.completesPrevious ? 1 : 0;
    primary = row.isPrimary() ? 1 : 0;
}

BEGIN_MESSAGE_MAP(ObjectiveRowDialog, CDialog)
ON_WM_CREATE()
ON_CBN_SELCHANGE(IDC_OBJECTIVE_KIND, &ObjectiveRowDialog::OnSelchangeObjectiveKind)
ON_BN_CLICKED(IDC_OBJECTIVE_MORE, &ObjectiveRowDialog::OnMore)
ON_BN_CLICKED(IDC_PRIMARY, &ObjectiveRowDialog::OnPrimary)
ON_WM_CLOSE()
END_MESSAGE_MAP()

void ObjectiveRowDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_PRIMARY, primaryBox);
    DDX_Control(pDX, IDC_COMPLETE_PREVIOUS, completePreviousBox);
    DDX_Control(pDX, IDC_OBJECTIVE_FIELDS, fieldsArea);
    DDX_Control(pDX, IDC_OBJECTIVE_KIND, kindList);
    DDX_Control(pDX, IDC_MARKER, markerBox);
    DDX_Check(pDX, IDC_MARKER, marker);
    DDX_Text(pDX, IDC_OBJECTIVE_DESCRIPTION, description);
    DDV_MaxChars(pDX, description, ObjectiveRowEdit::LONGEST_DESCRIPTION);
    DDX_Check(pDX, IDC_COMPLETE_PREVIOUS, completePrevious);
    DDX_Check(pDX, IDC_PRIMARY, primary);
}

int ObjectiveRowDialog::OnCreate(LPCREATESTRUCT lpCreateStruct)
{
    return CDialog::OnCreate(lpCreateStruct) != -1 ? 0 : -1;
}

BOOL ObjectiveRowDialog::OnInitDialog()
{
    CDialog::OnInitDialog();

    for (const int32_t kind : row.kinds())
    {
        const int item = kindList.AddString(objectiveKindName(kind));
        kindList.SetItemData(item, static_cast<DWORD_PTR>(kind));

        if (kind == row.kind())
        {
            kindList.SetCurSel(item);
        }
    }

    UpdateData(FALSE);
    showFields();
    return TRUE;
}

BOOL ObjectiveRowDialog::PreTranslateMessage(MSG* pMsg)
{
    return CWnd::PreTranslateMessage(pMsg);
}

void ObjectiveRowDialog::OnOK()
{
    // EB-156 fixed: the original does nothing, so Enter was dead once a box in here had the keys. The box this is a part of
    // takes it. Posted: it deletes this one.
    GetParent()->PostMessage(WM_COMMAND, IDOK);
}

void ObjectiveRowDialog::OnCancel()
{
    // EB-156 fixed: the original does nothing, so Esc was dead once a box in here had the keys. The box this is a part of
    // takes it. Posted: it deletes this one.
    GetParent()->PostMessage(WM_COMMAND, IDCANCEL);
}

void ObjectiveRowDialog::OnClose()
{
    Default();
}

void ObjectiveRowDialog::OnSelchangeObjectiveKind()
{
    // The fields' windows go before what they edit.
    fields.clear();
    row.chooseKind(static_cast<int32_t>(kindList.GetItemData(kindList.GetCurSel())));
    readRow();
    showFields();
    UpdateData(FALSE);
}

void ObjectiveRowDialog::OnMore()
{
    OnPrimary();

    if (ObjectiveMoreDialog(row.objective(), isMatch, this).DoModal() == IDOK)
    {
        showSettings();
    }
}

void ObjectiveRowDialog::OnPrimary()
{
    row.setPrimary(primaryBox.GetCheck() == BST_CHECKED);
    showSettings();
}

void ObjectiveRowDialog::showSettings()
{
    SetDlgItemText(IDC_OBJECTIVE_SETTINGS, row.settingsText());
}

void ObjectiveRowDialog::showFields()
{
    markerBox.ShowWindow(SW_SHOW);
    completePreviousBox.ShowWindow(SW_SHOW);
    markerBox.EnableWindow(row.mayHaveMarker() ? TRUE : FALSE);
    completePreviousBox.EnableWindow(row.mayCompletePrevious() ? TRUE : FALSE);
    primaryBox.EnableWindow(row.mayBePrimary() ? TRUE : FALSE);
    GetDlgItem(IDC_OBJECTIVE_MORE)->EnableWindow(row.hasMore() ? TRUE : FALSE);
    showSettings();

    if (!row.mayBePrimary())
    {
        primaryBox.SetCheck(BST_UNCHECKED);
    }

    constexpr auto FIELD_COLUMNS = static_cast<int32_t>(ObjectiveRowEdit::FIELD_COLUMNS);
    CRect area;
    fieldsArea.GetWindowRect(&area);
    ScreenToClient(&area);
    const int32_t gap = DialogLayout::across(*this, DialogLayout::APART_GAP);
    const int32_t width = (area.Width() - (FIELD_COLUMNS - 1) * gap) / FIELD_COLUMNS;
    CRect rect(area.left, area.top, area.left + width, area.bottom);
    const auto& edits = row.fields();

    for (size_t i = 0; i < edits.size(); i++)
    {
        // A target's, or an area's.
        fields.push_back(row.kind() == OBJECTIVE_MOVE_TO_AREA
                             ? std::unique_ptr<ParameterField>(std::make_unique<AreaField>(edits[i]))
                             : std::make_unique<TargetField>(edits[i]));
        fields.back()->createField(i < row.shownFields() ? SHOWN_FIELD : HIDDEN_FIELD, rect, this,
                                   static_cast<UINT>(i));
        rect.left = rect.right + gap;
        rect.right = rect.left + width;
    }

    markerBox.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_UPDATENOW);
}

bool ObjectiveRowDialog::take(EditorMap& map)
{
    UpdateData(TRUE);
    row.description = description;
    row.hasMarker = marker != 0;
    row.completesPrevious = completePrevious != 0;
    row.setPrimary(primary != 0);

    if (const CString message = row.take(map); !message.IsEmpty())
    {
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        MessageBox(message, caption, MB_OK);
        return false;
    }

    return true;
}
