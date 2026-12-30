#include "stdafx.h"
#include "ThingsDialog.h"

#include "DialogLayout.h"
#include "MissionForceText.h"
#include "resource.h"

#include <utility>

ThingsDialog::ThingsDialog(UINT dialogId, ForceEdit edit, ThingsOf thingsOf, std::span<const SearchList::Column> given,
                           std::span<const SearchList::Column> offered, CWnd* pParent)
    : CDialog(dialogId, pParent)
    , _edit(std::move(edit))
    , _things(thingsOf(_stock))
    , _givenColumns(given)
    , _offeredColumns(offered)
{
}

BEGIN_MESSAGE_MAP(ThingsDialog, CDialog)
ON_EN_CHANGE(IDC_THING_SEARCH, &ThingsDialog::OnSearchChanged)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_THING_LIST, &ThingsDialog::OnThingPicked)
ON_NOTIFY(NM_DBLCLK, IDC_THING_LIST, &ThingsDialog::OnThingDoubleClicked)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_FORCE_LIST, &ThingsDialog::OnLinePicked)
ON_NOTIFY(LVN_KEYDOWN, IDC_FORCE_LIST, &ThingsDialog::OnLineKey)
ON_BN_CLICKED(IDC_THING_ADD, &ThingsDialog::OnAdd)
ON_BN_CLICKED(IDC_FORCE_REMOVE, &ThingsDialog::OnRemove)
ON_EN_CHANGE(IDC_THING_NUMBER, &ThingsDialog::OnNumberChanged)
ON_EN_KILLFOCUS(IDC_THING_NUMBER, &ThingsDialog::OnNumberLeft)
END_MESSAGE_MAP()

void ThingsDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_FORCE_LIST, _lines);
    DDX_Control(pDX, IDC_THING_LIST, _thingList);
    DDX_Control(pDX, IDC_THING_NUMBER, _number);
}

BOOL ThingsDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    CWnd* search = GetDlgItem(IDC_THING_SEARCH);
    _lines.start(_givenColumns);
    _thingList.start(_offeredColumns, *search);
    std::vector<SearchList::Line> lines;

    for (const ForceThing& thing : _things)
    {
        const CString kind = forceKindText(thing.kind);
        lines.push_back({.key = lines.size(), .texts = {thing.name.c_str(), kind}, .kind = kind});
        lines.back().texts.resize(_offeredColumns.size());
    }

    _thingList.setLines(std::move(lines));
    showGiven();
    search->SetFocus();
    return FALSE;
}

void ThingsDialog::OnOK()
{
    if (_number.lacksNumber())
    {
        OnNumberLeft();
        GotoDlgCtrl(&_number);
        return;
    }

    CDialog::OnOK();
}

BOOL ThingsDialog::PreTranslateMessage(MSG* pMsg)
{
    // Enter adds what's picked, as its button does, rather than closing the box.
    if (_thingList.isEnter(*pMsg))
    {
        OnAdd();
        return TRUE;
    }

    return _thingList.takesKey(*pMsg) ? TRUE : CDialog::PreTranslateMessage(pMsg);
}

void ThingsDialog::showGiven()
{
    std::vector<SearchList::Line> lines;

    for (std::vector<CString>& texts : forceTexts(_edit))
    {
        texts.resize(_givenColumns.size());
        lines.push_back({.key = lines.size(), .texts = std::move(texts), .kind = {}});
    }

    _lines.setLines(std::move(lines));
    showCount();
    showLine();
}

void ThingsDialog::showLine()
{
    const std::optional<size_t> line = _lines.picked();
    const int32_t most = line.has_value() ? _edit.mostOf(*line) : 1;
    // A pilot is one.
    _number.show(most > 1 ? std::optional(_edit.lines()[*line].number) : std::nullopt, most);
    DialogLayout::enableButton(*this, IDC_FORCE_REMOVE, line.has_value(), _lines);
    DialogLayout::enableButton(*this, IDC_THING_ADD, _thingList.picked().has_value(), _thingList);
}

void ThingsDialog::OnSearchChanged()
{
    _thingList.search();
    showLine();
}

void ThingsDialog::OnThingPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (SearchList::isPickChanged(pNMHDR))
    {
        DialogLayout::enableButton(*this, IDC_THING_ADD, _thingList.picked().has_value(), _thingList);
    }

    *pResult = 0;
}

void ThingsDialog::OnThingDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    OnAdd();
    *pResult = 0;
}

void ThingsDialog::OnLinePicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (SearchList::isPickChanged(pNMHDR))
    {
        showLine();
    }

    *pResult = 0;
}

void ThingsDialog::OnLineKey(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (reinterpret_cast<const NMLVKEYDOWN*>(pNMHDR)->wVKey == VK_DELETE)
    {
        OnRemove();
    }

    *pResult = 0;
}

void ThingsDialog::OnAdd()
{
    if (const std::optional<size_t> thing = _thingList.picked(); thing.has_value())
    {
        const size_t line = _edit.add(_things[*thing]);
        showGiven();
        _lines.pick(line);
    }
}

void ThingsDialog::OnRemove()
{
    if (const std::optional<size_t> line = _lines.picked(); line.has_value())
    {
        _edit.remove(*line);
        // The one after it takes its place, picked.
        showGiven();
        _lines.pickLastIfNone();
    }
}

void ThingsDialog::OnNumberChanged()
{
    const std::optional<int32_t> number = _number.typed();
    const std::optional<size_t> line = _lines.picked();

    if (number.has_value() && line.has_value())
    {
        _edit.setNumber(*line, *number);
        std::vector<CString> texts = forceLineTexts(_edit, *line);
        texts.resize(_givenColumns.size());
        _lines.setTexts(*line, texts);
        showCount();
    }
}

void ThingsDialog::OnNumberLeft()
{
    showLine();
}
