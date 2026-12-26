#include "stdafx.h"
#include "ShopDialog.h"

#include "EditorText.h"
#include "MissionForceText.h"
#include "resource.h"

#include <iterator>
#include <utility>

namespace
{
    constexpr SearchList::Column COLUMNS[] = {{.title = IDS_COLUMN_NAME, .share = 3},
                                              {.title = IDS_COLUMN_KIND, .share = 2},
                                              {.title = IDS_COLUMN_FOR_SALE, .share = 2},
                                              {.title = IDS_COLUMN_CHANGED_FROM, .share = 2}};
    /// <summary>The choices of how many are for sale, by <see cref="ForSale"/>.</summary>
    constexpr UINT FOR_SALE_BUTTONS[] = {IDC_FOR_SALE_NONE, IDC_FOR_SALE_NO_LIMIT, IDC_FOR_SALE_NUMBER};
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

    for (size_t start = 0; start < SHOP_STARTS; start++)
    {
        _start.AddString(shopStartText(start));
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

void ShopDialog::showThings()
{
    const bool onlyChanged = IsDlgButtonChecked(IDC_ONLY_CHANGED) == BST_CHECKED;
    std::vector<SearchList::Line> lines;

    for (size_t line = 0; line < _edit.lines().size(); line++)
    {
        const ShopEdit::Line& thing = _edit.lines()[line];

        if (!onlyChanged || thing.forSale != thing.starts)
        {
            lines.push_back({.key = line, .texts = shopLineTexts(thing), .kind = forceKindText(thing.kind)});
        }
    }

    _things.setLines(std::move(lines));
    showPicked();
}

void ShopDialog::showPicked()
{
    const ShopChoice shown = shopChoiceOf(_edit, _things.allPicked());

    for (size_t choice = 0; choice < std::size(FOR_SALE_BUTTONS); choice++)
    {
        const auto forSale = static_cast<ForSale>(choice);
        const int button = static_cast<int>(FOR_SALE_BUTTONS[choice]);
        GetDlgItem(button)->EnableWindow(
            shown.canChoose && (forSale != ForSale::NoLimit || shown.canHaveNoLimit) ? TRUE : FALSE);
        CheckDlgButton(button, shown.choice == forSale ? BST_CHECKED : BST_UNCHECKED);
    }

    _number.show(shown.number, shown.most);
}

void ShopDialog::sellPicked(int32_t count)
{
    for (const size_t line : _things.allPicked())
    {
        _edit.setForSale(line, count);
        _things.setTexts(line, shopLineTexts(_edit.lines()[line]));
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
    const auto button = std::ranges::find(FOR_SALE_BUTTONS, nID);
    const auto choice = static_cast<ForSale>(button - std::begin(FOR_SALE_BUTTONS));
    sellPicked(shopChoiceOf(_edit, _things.allPicked()).countFor(choice));
    showPicked();

    if (choice == ForSale::Number)
    {
        GotoDlgCtrl(&_number);
    }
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
