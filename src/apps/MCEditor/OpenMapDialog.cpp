#include "stdafx.h"
#include "OpenMapDialog.h"
#include "DialogLayout.h"
#include "EditorFiles.h"
#include "EditorIcons.h"
#include "EditorText.h"
#include "MapDelete.h"
#include "MapListText.h"
#include "MapThumbnail.h"
#include "resource.h"

#include <algorithm>

namespace
{
    /// <summary>The list's columns: the map, the widest for a file's longest name, its mission's kind, and whose it is.</summary>
    constexpr SearchList::Column COLUMNS[] = {{.share = 3}, {.share = 1}, {.share = 1}};

    /// <summary>The missions' icons (makeMissionIcons).</summary>
    constexpr int SOLO_ICON = 0;
    constexpr int MATCH_ICON = 1;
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
END_MESSAGE_MAP()

void OpenMapDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_MISSION_LIST, _list);
    DDX_Control(pDX, IDC_MISSION_PREVIEW, _preview);
}

BOOL OpenMapDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    _list.SetImageList(&_icons, LVSIL_SMALL);
    _list.start(COLUMNS, *GetDlgItem(IDC_OPEN_SEARCH));
    CheckDlgButton(IDC_OPEN_MISSION, BST_CHECKED);
    showMaps();
    return TRUE;
}

BOOL OpenMapDialog::PreTranslateMessage(MSG* pMsg)
{
    return _list.takesKey(*pMsg) ? TRUE : CDialog::PreTranslateMessage(pMsg);
}

void OpenMapDialog::showMaps()
{
    std::vector<SearchList::Line> lines;

    for (const MapListing& map : _maps)
    {
        const int icon = !map.match.has_value() ? I_IMAGENONE : *map.match ? MATCH_ICON : SOLO_ICON;
        lines.push_back({.key = lines.size(),
                         .texts = {map.shown().c_str(), mapKindText(map), mapOwnerText(map)},
                         .kind = mapSearchText(map),
                         .icon = icon});
    }

    _list.setLines(std::move(lines));
    showPicked();
}

std::vector<MapListing>::iterator OpenMapDialog::picked()
{
    const std::optional<size_t> map = _list.picked();
    return map.has_value() ? _maps.begin() + static_cast<ptrdiff_t>(*map) : _maps.end();
}

void OpenMapDialog::showPicked()
{
    const auto map = picked();
    const bool any = map != _maps.end();

    if (any)
    {
        _preview.show(mapThumbnail(*map));
    }
    else
    {
        _preview.clear();
    }

    _preview.Invalidate();
    SetDlgItemText(IDC_OPEN_SIZE, any && map->tiles > 0 ? mapSizeText(*map) : CString());
    GetDlgItem(IDOK)->EnableWindow(any);
    GetDlgItem(IDC_OPEN_MISSION)->EnableWindow(any && map->match.has_value());
    // The one just deleted by it leaves the button with the keys.
    DialogLayout::enableButton(*this, IDC_DELETE, any && map->mayBeDeleted(), *GetDlgItem(IDC_OPEN_SEARCH));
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
    _list.search();
    showPicked();
}

void OpenMapDialog::OnMapPicked(NMHDR* pNMHDR, LRESULT* pResult)
{
    // Told of every change of an item: the one it's picked by is enough.
    if (SearchList::isPickChanged(pNMHDR))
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

    if (map == _maps.end() || !map->mayBeDeleted())
    {
        return;
    }

    CString question;
    question.Format(IDS_DELETE_MISSION_S, static_cast<LPCTSTR>(map->name));

    if (MessageBox(question, resourceText(IDS_MCEDITOR), MB_YESNO) != IDYES)
    {
        return;
    }

    deleteMap(_document.database, map->name);
    // One the game has too is the game's again. The lines are the maps' places, so the one picked would be another.
    _list.pickNone();
    _maps = _document.listMaps();
    showMaps();
}
