#include "stdafx.h"
#include "StartingForceDialog.h"

#include "DialogLayout.h"
#include "EditorText.h"
#include "EquipmentDialog.h"
#include "ForceKindText.h"
#include "resource.h"

#include <utility>

namespace
{
    constexpr SearchList::Column FORCE_COLUMNS[] = {{.title = IDS_COLUMN_NAME, .share = 5},
                                                    {.title = IDS_COLUMN_NUMBER, .share = 2},
                                                    {.title = IDS_COLUMN_EQUIPMENT, .share = 3}};
    constexpr SearchList::Column THING_COLUMNS[] = {{.title = IDS_COLUMN_NAME, .share = 2},
                                                    {.title = IDS_COLUMN_KIND, .share = 1}};
}

StartingForceDialog::StartingForceDialog(const MCMissionForce& force, CWnd* pParent)
    : CDialog(IDD, pParent), _things(forceThings(_stock)), _edit(force)
{
}

BEGIN_MESSAGE_MAP(StartingForceDialog, CDialog)
ON_EN_CHANGE(IDC_THING_SEARCH, &StartingForceDialog::OnSearchChanged)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_THING_LIST, &StartingForceDialog::OnThingPicked)
ON_NOTIFY(NM_DBLCLK, IDC_THING_LIST, &StartingForceDialog::OnThingDoubleClicked)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_FORCE_LIST, &StartingForceDialog::OnLinePicked)
ON_NOTIFY(NM_DBLCLK, IDC_FORCE_LIST, &StartingForceDialog::OnLineDoubleClicked)
ON_NOTIFY(LVN_KEYDOWN, IDC_FORCE_LIST, &StartingForceDialog::OnLineKey)
ON_BN_CLICKED(IDC_THING_ADD, &StartingForceDialog::OnAdd)
ON_BN_CLICKED(IDC_FORCE_REMOVE, &StartingForceDialog::OnRemove)
ON_EN_CHANGE(IDC_THING_NUMBER, &StartingForceDialog::OnNumberChanged)
ON_EN_KILLFOCUS(IDC_THING_NUMBER, &StartingForceDialog::OnNumberLeft)
ON_BN_CLICKED(IDC_EQUIPMENT, &StartingForceDialog::OnEquipment)
END_MESSAGE_MAP()

void StartingForceDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_FORCE_LIST, _lines);
    DDX_Control(pDX, IDC_THING_LIST, _thingList);
    DDX_Control(pDX, IDC_THING_NUMBER, _number);
}

BOOL StartingForceDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    CWnd* search = GetDlgItem(IDC_THING_SEARCH);
    _lines.start(FORCE_COLUMNS);
    _thingList.start(THING_COLUMNS, *search);
    std::vector<SearchList::Line> lines;

    for (const ForceThing& thing : _things)
    {
        const CString kind = forceKindText(thing.kind);
        lines.push_back({.key = lines.size(), .texts = {thing.name.c_str(), kind}, .kind = kind});
    }

    _thingList.setLines(std::move(lines));
    showForce();
    search->SetFocus();
    return FALSE;
}

void StartingForceDialog::OnOK()
{
    if (_number.lacksNumber())
    {
        OnNumberLeft();
        GotoDlgCtrl(&_number);
        return;
    }

    CDialog::OnOK();
}

BOOL StartingForceDialog::PreTranslateMessage(MSG* pMsg)
{
    // Enter adds what's picked, as its button does, rather than closing the box.
    if (_thingList.isEnter(*pMsg))
    {
        OnAdd();
        return TRUE;
    }

    return _thingList.takesKey(*pMsg) ? TRUE : CDialog::PreTranslateMessage(pMsg);
}

std::vector<CString> StartingForceDialog::textsOf(size_t line) const
{
    const ForceEdit::Line shown = _edit.lines()[line];
    CString number;
    number.Format("%d", shown.number);
    const CString equipment = _edit.unitOf(line) == nullptr
                                  ? CString()
                                  : resourceText(shown.hasOwnEquipment ? IDS_EQUIPMENT_OWN : IDS_EQUIPMENT_STOCK);
    return {shown.name.c_str(), number, equipment};
}

void StartingForceDialog::showForce()
{
    std::vector<SearchList::Line> lines;

    for (size_t line = 0; line < _edit.lines().size(); line++)
    {
        lines.push_back({.key = line, .texts = textsOf(line), .kind = {}});
    }

    _lines.setLines(std::move(lines));
    showCount();
    showLine();
}

void StartingForceDialog::showCount()
{
    CString units;
    units.Format(IDS_FORCE_UNITS, static_cast<int>(MCUnitsIn(_edit.force())), static_cast<int>(MCForceLimit::Owned));
    SetDlgItemText(IDC_FORCE_UNITS, units);
    const std::string mistake = _edit.mistake();
    SetDlgItemText(IDC_FORCE_MISTAKE, mistake.c_str());
    DialogLayout::enableButton(*this, IDOK, mistake.empty(), _lines);
}

void StartingForceDialog::showLine()
{
    const std::optional<size_t> line = _lines.picked();
    const int32_t most = line.has_value() ? _edit.mostOf(*line) : 1;
    // A pilot is one.
    _number.show(most > 1 ? std::optional(_edit.lines()[*line].number) : std::nullopt, most);
    DialogLayout::enableButton(*this, IDC_EQUIPMENT, line.has_value() && _edit.unitOf(*line) != nullptr, _lines);
    DialogLayout::enableButton(*this, IDC_FORCE_REMOVE, line.has_value(), _lines);
    DialogLayout::enableButton(*this, IDC_THING_ADD, _thingList.picked().has_value(), _thingList);
}

void StartingForceDialog::OnSearchChanged()
{
    _thingList.search();
    showLine();
}

void StartingForceDialog::OnThingPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (SearchList::isPickChanged(pNMHDR))
    {
        DialogLayout::enableButton(*this, IDC_THING_ADD, _thingList.picked().has_value(), _thingList);
    }

    *pResult = 0;
}

void StartingForceDialog::OnThingDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    OnAdd();
    *pResult = 0;
}

void StartingForceDialog::OnLinePicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (SearchList::isPickChanged(pNMHDR))
    {
        showLine();
    }

    *pResult = 0;
}

void StartingForceDialog::OnLineDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    OnEquipment();
    *pResult = 0;
}

void StartingForceDialog::OnLineKey(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (reinterpret_cast<const NMLVKEYDOWN*>(pNMHDR)->wVKey == VK_DELETE)
    {
        OnRemove();
    }

    *pResult = 0;
}

void StartingForceDialog::OnAdd()
{
    if (const std::optional<size_t> thing = _thingList.picked(); thing.has_value())
    {
        const size_t line = _edit.add(_things[*thing]);
        showForce();
        _lines.pick(line);
    }
}

void StartingForceDialog::OnRemove()
{
    if (const std::optional<size_t> line = _lines.picked(); line.has_value())
    {
        _edit.remove(*line);
        // The one after it takes its place, picked.
        showForce();
        _lines.pickLastIfNone();
    }
}

void StartingForceDialog::OnNumberChanged()
{
    const std::optional<int32_t> number = _number.typed();
    const std::optional<size_t> line = _lines.picked();

    if (number.has_value() && line.has_value())
    {
        _edit.setNumber(*line, *number);
        _lines.setTexts(*line, textsOf(*line));
        showCount();
    }
}

void StartingForceDialog::OnNumberLeft()
{
    showLine();
}

void StartingForceDialog::OnEquipment()
{
    const std::optional<size_t> line = _lines.picked();
    const MCStartingUnit* unit = line.has_value() ? _edit.unitOf(*line) : nullptr;

    if (unit == nullptr)
    {
        return;
    }

    EquipmentDialog dialog(_stock, unit->Type, unit->Equipment, static_cast<size_t>(unit->Number), this);

    if (dialog.DoModal() == IDOK)
    {
        _edit.setEquipment(*line, dialog.equipment());
        showForce();
    }
}
