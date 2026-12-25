#include "stdafx.h"
#include "OpenMapDialog.h"
#include "EditorFiles.h"
#include "EditorIcons.h"
#include "GameFiles.h"
#include "MapDelete.h"
#include "network/MCNameSearch.h"
#include "resource.h"

#include <algorithm>
#include <numeric>

namespace
{
    /// <summary>The list's columns: the map, its mission's kind, and whose it is.</summary>
    enum Column
    {
        MAP_COLUMN,
        KIND_COLUMN,
        OWNER_COLUMN,
        COLUMNS,
    };

    /// <summary>The missions' icons (makeMissionIcons).</summary>
    constexpr int SOLO_ICON = 0;
    constexpr int MATCH_ICON = 1;

    CString stringOf(UINT id)
    {
        CString text;
        text.LoadString(id);
        return text;
    }

    /// <summary>What the list says of <paramref name="map"/>'s mission: nothing when it has none.</summary>
    CString kindOf(const MapListing& map)
    {
        return map.match.has_value() ? stringOf(*map.match ? IDS_MAP_OF_MATCH : IDS_MAP_OF_SOLO) : CString();
    }

    CString ownerOf(const MapListing& map)
    {
        return stringOf(map.own ? IDS_MAP_YOURS : IDS_MAP_OF_GAME);
    }
}

OpenMapDialog::OpenMapDialog(MapDocument& document, CWnd* pParent)
    : CDialog(IDD, pParent), _document(document), _maps(document.listMaps())
{
    makeMissionIcons(_icons);
}

BEGIN_MESSAGE_MAP(OpenMapDialog, CDialog)
ON_EN_CHANGE(IDC_OPEN_SEARCH, &OpenMapDialog::OnSearchChanged)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_MISSION_LIST, &OpenMapDialog::OnMapPicked)
ON_NOTIFY(NM_DBLCLK, IDC_MISSION_LIST, &OpenMapDialog::OnMapDoubleClicked)
ON_NOTIFY(LVN_KEYDOWN, IDC_MISSION_LIST, &OpenMapDialog::OnListKey)
ON_BN_CLICKED(IDC_DELETE, &OpenMapDialog::OnDelete)
ON_WM_SIZE()
END_MESSAGE_MAP()

void OpenMapDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_MISSION_LIST, _list);
    DDX_Control(pDX, IDC_MISSION_PREVIEW, _preview);
}

BOOL OpenMapDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    _list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    _list.SetImageList(&_icons, LVSIL_SMALL);

    for (int column = 0; column < COLUMNS; column++)
    {
        _list.InsertColumn(column, "", LVCFMT_LEFT, 0);
    }

    sizeColumns();
    CheckDlgButton(IDC_OPEN_MISSION, BST_CHECKED);
    showMaps();
    return TRUE;
}

BOOL OpenMapDialog::PreTranslateMessage(MSG* pMsg)
{
    const CWnd* search = GetDlgItem(IDC_OPEN_SEARCH);

    if (pMsg->message == WM_KEYDOWN && (pMsg->wParam == VK_UP || pMsg->wParam == VK_DOWN) && search != nullptr &&
        pMsg->hwnd == search->m_hWnd)
    {
        _list.SendMessage(WM_KEYDOWN, pMsg->wParam, pMsg->lParam);
        return TRUE;
    }

    return CDialog::PreTranslateMessage(pMsg);
}

void OpenMapDialog::showMaps()
{
    CString typed;
    GetDlgItemText(IDC_OPEN_SEARCH, typed);
    typed.Trim();
    std::vector<size_t> shown;

    if (typed.IsEmpty())
    {
        shown.resize(_maps.size());
        std::iota(shown.begin(), shown.end(), size_t{0});
    }
    else
    {
        std::vector<MCSearchName> names;
        std::ranges::transform(_maps, std::back_inserter(names),
                               [](const MapListing& map)
                               {
                                   // Its files' name finds one the game calls something else.
                                   const CString kind = kindOf(map) + " " + ownerOf(map) + " " + map.name;
                                   return MCSearchName{.Name = map.shown(), .Kind = kind.GetString()};
                               });
        shown = MCSearchNames(names, typed.GetString());
    }

    _list.SetRedraw(FALSE);
    _list.DeleteAllItems();

    for (const size_t index : shown)
    {
        const MapListing& map = _maps[index];
        const int icon = !map.match.has_value() ? I_IMAGENONE : *map.match ? MATCH_ICON : SOLO_ICON;
        const int item = _list.InsertItem(_list.GetItemCount(), map.shown().c_str(), icon);
        _list.SetItemText(item, KIND_COLUMN, kindOf(map));
        _list.SetItemText(item, OWNER_COLUMN, ownerOf(map));
        _list.SetItemData(item, index);
    }

    // What was typed finds a map to open with Enter.
    if (!typed.IsEmpty() && !shown.empty())
    {
        _list.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }

    _list.SetRedraw(TRUE);
    _list.Invalidate();
    showPicked();
}

std::vector<MapListing>::iterator OpenMapDialog::picked()
{
    const int item = _list.GetNextItem(-1, LVNI_SELECTED);
    return item < 0 ? _maps.end() : _maps.begin() + static_cast<ptrdiff_t>(_list.GetItemData(item));
}

void OpenMapDialog::showPicked()
{
    const auto map = picked();
    const bool any = map != _maps.end();

    if (any)
    {
        const GameFiles files(EditorDataPath() + "\\");
        const CString path = "data\\terrain\\" + map->name + ".tga";
        _preview.load(files.folder() + path, files.read(path.GetString()));
    }
    else
    {
        _preview.clear();
    }

    _preview.Invalidate();
    GetDlgItem(IDOK)->EnableWindow(any);
    GetDlgItem(IDC_OPEN_MISSION)->EnableWindow(any && map->match.has_value());
    // The game's own stay.
    GetDlgItem(IDC_DELETE)->EnableWindow(any && map->own);
}

void OpenMapDialog::sizeColumns()
{
    // The name's column is the widest, for a file's longest.
    constexpr int NAME_SHARE = 2;
    constexpr int SHARES = NAME_SHARE + COLUMNS - 1;
    CRect client;
    _list.GetClientRect(&client);
    // With room for the scroll bar, whether it shows or not.
    CRect window;
    _list.GetWindowRect(&window);
    const int width = (std::min)(client.Width(), window.Width() - GetSystemMetrics(SM_CXVSCROLL)) / SHARES;

    for (int column = 0; column < COLUMNS; column++)
    {
        _list.SetColumnWidth(column, column == MAP_COLUMN ? width * NAME_SHARE : width);
    }
}

void OpenMapDialog::OnOK()
{
    const auto map = picked();

    if (map == _maps.end())
    {
        return;
    }

    chosen = *map;
    withMission = map->match.has_value() && IsDlgButtonChecked(IDC_OPEN_MISSION) == BST_CHECKED;
    CDialog::OnOK();
}

void OpenMapDialog::OnSearchChanged()
{
    showMaps();
}

void OpenMapDialog::OnMapPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    // Told of every change of an item: the one it's picked by is enough.
    if (const auto* change = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
        ((change->uNewState ^ change->uOldState) & LVIS_SELECTED) != 0)
    {
        showPicked();
    }

    *pResult = 0;
}

void OpenMapDialog::OnMapDoubleClicked([[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;
    OnOK();
}

void OpenMapDialog::OnListKey(NMHDR* pNMHDR, LRESULT* pResult)
{
    if (reinterpret_cast<NMLVKEYDOWN*>(pNMHDR)->wVKey == VK_DELETE)
    {
        OnDelete();
    }

    *pResult = 0;
}

void OpenMapDialog::OnDelete()
{
    const auto map = picked();

    if (map == _maps.end() || !map->own)
    {
        return;
    }

    CString question;
    question.Format(IDS_DELETE_MISSION_S, static_cast<LPCTSTR>(map->name));

    if (MessageBox(question, stringOf(IDS_MCEDITOR), MB_YESNO) != IDYES)
    {
        return;
    }

    deleteMap(_document.database, map->name);
    // One the game has too is the game's again.
    _maps = _document.listMaps();
    showMaps();
}

void OpenMapDialog::OnSize(UINT nType, int cx, int cy)
{
    CDialog::OnSize(nType, cx, cy);

    if (_list.m_hWnd != nullptr)
    {
        sizeColumns();
    }
}
