#include "stdafx.h"
#include "ShopDialog.h"

#include "EditorText.h"
#include "ForceKindText.h"
#include "resource.h"

#include <iterator>
#include <utility>

namespace
{
    constexpr SearchList::Column COLUMNS[] = {{.title = IDS_COLUMN_NAME, .share = 3},
                                              {.title = IDS_COLUMN_KIND, .share = 2},
                                              {.title = IDS_COLUMN_FOR_SALE, .share = 2},
                                              {.title = IDS_COLUMN_CHANGED_FROM, .share = 2}};
    /// <summary>The shops it can start with, by <see cref="MCShopStart"/>.</summary>
    constexpr UINT START_NAMES[] = {IDS_SHOP_INNER_SPHERE, IDS_SHOP_CLAN, IDS_SHOP_NOTHING};
    /// <summary>The choices of how many are for sale.</summary>
    constexpr UINT FOR_SALE_BUTTONS[] = {IDC_FOR_SALE_NONE, IDC_FOR_SALE_NO_LIMIT, IDC_FOR_SALE_NUMBER};

    CString countText(int32_t count)
    {
        CString text;

        if (count < 0)
        {
            text.LoadString(IDS_FOR_SALE_NO_LIMIT);
        }
        else if (count == MCShopCount::None)
        {
            text.LoadString(IDS_FOR_SALE_NONE);
        }
        else
        {
            text.Format("%d", count);
        }

        return text;
    }

    UINT buttonOf(int32_t count)
    {
        if (count == MCShopCount::None)
        {
            return IDC_FOR_SALE_NONE;
        }

        return count < 0 ? IDC_FOR_SALE_NO_LIMIT : IDC_FOR_SALE_NUMBER;
    }
}

ShopDialog::ShopDialog(const MCMissionShop& shop, MCShopStart base, CWnd* pParent)
    : CDialog(IDD, pParent), _edit(_stock, shop, base)
{
}

BEGIN_MESSAGE_MAP(ShopDialog, CDialog)
ON_CBN_SELCHANGE(IDC_SHOP_START, &ShopDialog::OnStartChanged)
ON_EN_CHANGE(IDC_THING_SEARCH, &ShopDialog::OnSearchChanged)
ON_BN_CLICKED(IDC_ONLY_CHANGED, &ShopDialog::OnOnlyChanged)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_THING_LIST, &ShopDialog::OnThingPicked)
ON_COMMAND_RANGE(IDC_FOR_SALE_NONE, IDC_FOR_SALE_NUMBER, &ShopDialog::OnForSaleRange)
ON_EN_CHANGE(IDC_THING_NUMBER, &ShopDialog::OnNumberChanged)
ON_EN_KILLFOCUS(IDC_THING_NUMBER, &ShopDialog::OnNumberLeft)
END_MESSAGE_MAP()

void ShopDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_THING_LIST, _things);
    DDX_Control(pDX, IDC_SHOP_START, _start);
    DDX_Control(pDX, IDC_THING_NUMBER, _number);
}

BOOL ShopDialog::OnInitDialog()
{
    CDialog::OnInitDialog();

    for (const UINT name : START_NAMES)
    {
        _start.AddString(resourceText(name));
    }

    _start.SetCurSel(static_cast<int>(_edit.start()));

    // Windows takes the keys' coming to a choice, when none is chosen yet, for a click on it.
    for (const UINT button : FOR_SALE_BUTTONS)
    {
        SendDlgItemMessage(static_cast<int>(button), BM_SETDONTCLICK, TRUE);
    }

    CWnd* search = GetDlgItem(IDC_THING_SEARCH);
    _things.start(COLUMNS, *search);
    showThings();
    search->SetFocus();
    return FALSE;
}

void ShopDialog::OnOK()
{
    if (_number.lacksNumber())
    {
        OnNumberLeft();
        GotoDlgCtrl(&_number);
        return;
    }

    CDialog::OnOK();
}

BOOL ShopDialog::PreTranslateMessage(MSG* pMsg)
{
    // Enter in the search goes on to what it found, rather than closing the box.
    if (_things.isEnter(*pMsg) && pMsg->hwnd != _things.m_hWnd)
    {
        _things.SetFocus();
        return TRUE;
    }

    return _things.takesKey(*pMsg) ? TRUE : CDialog::PreTranslateMessage(pMsg);
}

std::vector<CString> ShopDialog::textsOf(size_t line) const
{
    const ShopEdit::Line& thing = _edit.lines()[line];
    return {thing.name.c_str(), forceKindText(thing.kind), countText(thing.forSale),
            thing.forSale != thing.starts ? countText(thing.starts) : CString()};
}

void ShopDialog::showThings()
{
    const bool onlyChanged = IsDlgButtonChecked(IDC_ONLY_CHANGED) == BST_CHECKED;
    std::vector<SearchList::Line> lines;

    for (size_t line = 0; line < _edit.lines().size(); line++)
    {
        const ShopEdit::Line& thing = _edit.lines()[line];

        if (!onlyChanged || thing.forSale != thing.starts)
        {
            lines.push_back({.key = line, .texts = textsOf(line), .kind = forceKindText(thing.kind)});
        }
    }

    _things.setLines(std::move(lines));
    showPicked();
}

std::optional<int32_t> ShopDialog::forSaleOfPicked() const
{
    const std::vector<size_t> picked = _things.allPicked();

    if (picked.empty())
    {
        return std::nullopt;
    }

    const int32_t first = _edit.lines()[picked.front()].forSale;
    const bool areSame = std::ranges::all_of(picked, [&](size_t line) { return _edit.lines()[line].forSale == first; });
    return areSame ? std::optional(first) : std::nullopt;
}

void ShopDialog::showPicked()
{
    const std::vector<size_t> picked = _things.allPicked();
    const std::optional<int32_t> forSale = forSaleOfPicked();
    // A shop has one of a pilot, or none.
    const bool arePilots =
        std::ranges::all_of(picked, [this](size_t line) { return _edit.lines()[line].kind == ForceKind::Pilot; });

    for (const UINT button : FOR_SALE_BUTTONS)
    {
        GetDlgItem(static_cast<int>(button))
            ->EnableWindow(!picked.empty() && (button != IDC_FOR_SALE_NO_LIMIT || !arePilots) ? TRUE : FALSE);
        CheckDlgButton(static_cast<int>(button),
                       forSale.has_value() && buttonOf(*forSale) == button ? BST_CHECKED : BST_UNCHECKED);
    }

    const bool isNumber = forSale.has_value() && *forSale > 0;
    _number.show(isNumber ? forSale : std::nullopt, arePilots ? 1 : MCForceLimit::Copies);
}

void ShopDialog::sellPicked(int32_t count)
{
    for (const size_t line : _things.allPicked())
    {
        _edit.setForSale(line, count);
        _things.setTexts(line, textsOf(line));
    }
}

void ShopDialog::OnStartChanged()
{
    _edit.setStart(static_cast<MCShopStart>(_start.GetCurSel()));
    showThings();
}

void ShopDialog::OnSearchChanged()
{
    _things.search();
    showPicked();
}

void ShopDialog::OnOnlyChanged()
{
    showThings();
}

void ShopDialog::OnThingPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (SearchList::isPickChanged(pNMHDR))
    {
        showPicked();
    }

    *pResult = 0;
}

void ShopDialog::OnForSaleRange(UINT nID)
{
    if (nID == IDC_FOR_SALE_NUMBER)
    {
        const std::optional<int32_t> forSale = forSaleOfPicked();
        sellPicked(forSale.has_value() && *forSale > 0 ? *forSale : 1);
        showPicked();
        GotoDlgCtrl(&_number);
        return;
    }

    sellPicked(nID == IDC_FOR_SALE_NONE ? MCShopCount::None : MCShopCount::NoLimit);
    showPicked();
}

void ShopDialog::OnNumberChanged()
{
    if (const std::optional<int32_t> number = _number.typed(); number.has_value())
    {
        sellPicked(*number);
    }
}

void ShopDialog::OnNumberLeft()
{
    showPicked();
}
