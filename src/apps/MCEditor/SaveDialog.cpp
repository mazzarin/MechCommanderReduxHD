#include "stdafx.h"
#include "SaveDialog.h"
#include "DaoDatabase.h"
#include "EditorIcons.h"
#include "MapName.h"
#include "MapDelete.h"
#include "SaveName.h"
#include "resource.h"
#include "EditorFiles.h"

namespace
{
    /// <summary>A map file's extension.</summary>
    const char* const MAP_EXTENSION = ".fit";

    /// <summary>The game folder the editor works in (the original's Paths\DataPath), without a backslash.</summary>
    CString settingsDataPath()
    {
        return EditorDataPath();
    }
}

SaveDialog::SaveDialog(DaoDatabase* database, bool saving, CWnd* pParent)
    : CDialog(IDD, pParent), _saving(saving), _database(database)
{
    _name = "";
    makeMissionIcons(_icons);
}

BEGIN_MESSAGE_MAP(SaveDialog, CDialog)
ON_NOTIFY(LVN_ITEMCHANGED, IDC_SAVE_FILES, &SaveDialog::OnItemchangedSaveFiles)
ON_NOTIFY(LVN_KEYDOWN, IDC_SAVE_FILES, &SaveDialog::OnKeydownSaveFiles)
ON_NOTIFY(NM_DBLCLK, IDC_SAVE_FILES, &SaveDialog::OnDblclkSaveFiles)
END_MESSAGE_MAP()

void SaveDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_SAVE_FILES, _list);
    DDX_Text(pDX, IDC_MAP_NAME, _name);
    DDV_MaxChars(pDX, _name, MAP_NAME_LIMIT);
}

BOOL SaveDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    CString pattern = settingsDataPath();
    pattern += "\\Data\\Terrain\\*.fit";
    _list.SetImageList(&_icons, LVSIL_SMALL);
    CFileFind finder;

    if (!finder.FindFile(pattern, 0))
    {
        if (!_saving)
        {
            CString message;
            message.LoadString(IDS_CURRENTLY_THERE_ARE_NO);
            CString title;
            title.LoadString(IDS_MCEDITOR);
            MessageBox(message, title, MB_OK);
            EndDialog(IDCANCEL);
        }

        return TRUE;
    }

    int count = 0;
    BOOL more;

    do
    {
        more = finder.FindNextFile();
        CString name = finder.GetFileName();
        name = name.Left(name.GetLength() - static_cast<int>(std::strlen(MAP_EXTENSION)));
        _list.InsertItem(LVIF_TEXT, count, name, 0, 0, 0, 0);
        count++;
    } while (more);

    return TRUE;
}

void SaveDialog::OnOK()
{
    if (!UpdateData(TRUE))
    {
        return;
    }

    const SaveName chosen = saveNameOf(_name);
    CString title;
    title.LoadString(IDS_MCEDITOR);

    if (chosen.path.IsEmpty())
    {
        MessageBox(chosen.refusal, title, MB_OK);
        return;
    }

    mapPath = chosen.path;

    if (chosen.question.IsEmpty() || MessageBox(chosen.question, title, MB_YESNO) == IDYES)
    {
        CDialog::OnOK();
    }
}

void SaveDialog::OnItemchangedSaveFiles(NMHDR* pNMHDR, LRESULT* pResult)
{
    const auto* item = reinterpret_cast<NMLISTVIEW*>(pNMHDR);
    UpdateData(TRUE);
    _name = _list.GetItemText(item->iItem, 0);
    UpdateData(FALSE);
    *pResult = 0;
}

void SaveDialog::OnKeydownSaveFiles(NMHDR* pNMHDR, LRESULT* pResult)
{
    const auto* key = reinterpret_cast<NMLVKEYDOWN*>(pNMHDR);

    if (key->wVKey == VK_DELETE)
    {
        UpdateData(TRUE);

        if (!_name.IsEmpty())
        {
            CString question;
            question.Format(IDS_DELETE_MISSION_S, static_cast<const char*>(_name));
            CString title;
            title.LoadString(IDS_MCEDITOR);

            if (MessageBox(question, title, MB_YESNO) == IDYES)
            {
                const int item = _list.GetNextItem(-1, LVNI_SELECTED);
                // The original asks for the next selected item too and ignores the answer.
                _list.GetNextItem(item, LVNI_SELECTED);

                if (item == -1)
                {
                    return;
                }

                if (const int dot = _name.ReverseFind('.'); dot != -1)
                {
                    _name = _name.Left(dot);
                }

                if (!deleteMap(*_database, _name))
                {
                    return;
                }

                _list.DeleteItem(item);
                _name = "";
                UpdateData(FALSE);
            }
        }
    }

    *pResult = 0;
}

void SaveDialog::OnDblclkSaveFiles(NMHDR* pNMHDR, LRESULT* pResult)
{
    OnItemchangedSaveFiles(pNMHDR, pResult);
    *pResult = 0;
    OnOK();
}
