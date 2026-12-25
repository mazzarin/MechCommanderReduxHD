#include "stdafx.h"
#include "EquipmentDialog.h"

#include "DialogLayout.h"
#include "EditorText.h"
#include "resource.h"

#include <cmath>
#include <format>
#include <utility>

namespace
{
    constexpr SearchList::Column UNIT_COLUMNS[] = {{.title = IDS_COLUMN_PART, .share = 3},
                                                   {.title = IDS_COLUMN_NUMBER, .share = 1},
                                                   {.title = IDS_COLUMN_TONS, .share = 1}};
    constexpr SearchList::Column PART_COLUMNS[] = {{.title = IDS_COLUMN_PART, .share = 3},
                                                   {.title = IDS_COLUMN_TONS, .share = 1}};

    /// <summary>A number of tons as the lists have it: 9.5, 0.25, 4.</summary>
    CString tonsText(double tons)
    {
        constexpr double HUNDREDTHS = 100.0;
        return std::format("{}", std::round(tons * HUNDREDTHS) / HUNDREDTHS).c_str();
    }
}

EquipmentDialog::EquipmentDialog(MissionStock& stock, const std::string& type,
                                 std::optional<std::vector<MCNamedCount>> equipment, size_t units, CWnd* pParent)
    : CDialog(IDD, pParent)
    , _edit(stock, type, std::move(equipment))
    , _before(_edit.equipment())
    , _type(type)
    , _units(units)
{
}

BEGIN_MESSAGE_MAP(EquipmentDialog, CDialog)
ON_EN_CHANGE(IDC_PART_SEARCH, &EquipmentDialog::OnSearchChanged)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_UNIT_PARTS, &EquipmentDialog::OnPicked)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_PART_LIST, &EquipmentDialog::OnPicked)
ON_NOTIFY(NM_DBLCLK, IDC_PART_LIST, &EquipmentDialog::OnPartDoubleClicked)
ON_NOTIFY(LVN_KEYDOWN, IDC_UNIT_PARTS, &EquipmentDialog::OnUnitKey)
ON_BN_CLICKED(IDC_PART_ADD, &EquipmentDialog::OnAdd)
ON_BN_CLICKED(IDC_PART_TAKE_OFF, &EquipmentDialog::OnTakeOff)
ON_BN_CLICKED(IDC_EQUIPMENT_STOCK, &EquipmentDialog::OnStock)
END_MESSAGE_MAP()

void EquipmentDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_UNIT_PARTS, _has);
    DDX_Control(pDX, IDC_PART_LIST, _parts);
}

BOOL EquipmentDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    CString title;

    if (_units > 1)
    {
        title.Format(IDS_EQUIPMENT_OF_UNITS, _type.c_str(), static_cast<int>(_units));
    }
    else
    {
        title.Format(IDS_EQUIPMENT_OF_S, _type.c_str());
    }

    SetWindowText(title);
    CWnd* search = GetDlgItem(IDC_PART_SEARCH);
    _has.start(UNIT_COLUMNS);
    _parts.start(PART_COLUMNS, *search);
    std::vector<SearchList::Line> lines;

    for (const EquipmentEdit::Part& part : _edit.offered())
    {
        lines.push_back({.key = lines.size(), .texts = {part.name.c_str(), tonsText(part.tons)}, .kind = {}});
    }

    _parts.setLines(std::move(lines));
    showUnit();
    search->SetFocus();
    return FALSE;
}

BOOL EquipmentDialog::PreTranslateMessage(MSG* pMsg)
{
    // Enter adds the part picked, as its button does, rather than closing the box.
    if (_parts.isEnter(*pMsg))
    {
        OnAdd();
        return TRUE;
    }

    return _parts.takesKey(*pMsg) ? TRUE : CDialog::PreTranslateMessage(pMsg);
}

void EquipmentDialog::showUnit()
{
    std::vector<SearchList::Line> lines;

    for (const MCNamedCount& part : _edit.has())
    {
        CString number;
        number.Format("%d", part.Count);
        lines.push_back({.key = lines.size(),
                         .texts = {part.Name.c_str(), number, tonsText(_edit.tonsOf(part.Name) * part.Count)},
                         .kind = {}});
    }

    _has.setLines(std::move(lines));
    const MCEquippedUnit& unit = _edit.checked();
    CString tons;
    tons.Format(IDS_TONS_FREE, static_cast<LPCTSTR>(tonsText((std::max)(unit.FreeTons, 0.0))));
    SetDlgItemText(IDC_TONS_FREE, tons);
    SetDlgItemText(IDC_FORCE_MISTAKE, unit.Mistakes.empty() ? "" : sentenceOf(unit.Mistakes.front().What).c_str());
    enableButtons();
}

void EquipmentDialog::enableButtons()
{
    CWnd& search = *GetDlgItem(IDC_PART_SEARCH);
    DialogLayout::enableButton(*this, IDC_PART_ADD, _parts.picked().has_value(), search);
    DialogLayout::enableButton(*this, IDC_PART_TAKE_OFF, _has.picked().has_value(), _has);
    DialogLayout::enableButton(*this, IDC_EQUIPMENT_STOCK, !_edit.isStock(), _has);
    DialogLayout::enableButton(*this, IDOK, _edit.checked().Mistakes.empty(), search);
}

void EquipmentDialog::OnSearchChanged()
{
    _parts.search();
    enableButtons();
}

void EquipmentDialog::OnPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (SearchList::isPickChanged(pNMHDR))
    {
        enableButtons();
    }

    *pResult = 0;
}

void EquipmentDialog::OnPartDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    OnAdd();
    *pResult = 0;
}

void EquipmentDialog::OnUnitKey(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (reinterpret_cast<const NMLVKEYDOWN*>(pNMHDR)->wVKey == VK_DELETE)
    {
        OnTakeOff();
    }

    *pResult = 0;
}

void EquipmentDialog::OnAdd()
{
    const std::optional<size_t> picked = _parts.picked();

    if (!picked.has_value())
    {
        return;
    }

    const std::string& part = _edit.offered()[*picked].name;
    _edit.add(part);
    showUnit();
    const auto line = std::ranges::find(_edit.has(), part, &MCNamedCount::Name);
    _has.pick(static_cast<size_t>(line - _edit.has().begin()));
}

void EquipmentDialog::OnTakeOff()
{
    if (const std::optional<size_t> picked = _has.picked(); picked.has_value())
    {
        // A copy: its line may go.
        const std::string part = _edit.has()[*picked].Name;
        _edit.takeOff(part);
        showUnit();
        _has.pickLastIfNone();
    }
}

void EquipmentDialog::OnStock()
{
    _edit.reset();
    showUnit();
}
