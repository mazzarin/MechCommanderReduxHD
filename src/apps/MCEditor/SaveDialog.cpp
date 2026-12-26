#include "stdafx.h"
#include "SaveDialog.h"
#include "DaoDatabase.h"
#include "EditorIcons.h"
#include "FinishedMaps.h"
#include "GameFiles.h"
#include "MapName.h"
#include "MapDelete.h"
#include "resource.h"
#include "EditorFiles.h"

namespace
{
    /// <summary>A map file's extension.</summary>
    const char* const MAP_EXTENSION = ".fit";
    /// <summary>Said of a name one of the map maker's campaigns has (isCampaignName).</summary>
    const char* const CAMPAIGNS_NAME = "%s is a campaign's name too. Choose another name.";

    /// <summary>The game folder the editor works in (the original's Paths\DataPath), without a backslash.</summary>
    CString settingsDataPath()
    {
        return EditorDataPath();
    }

    /// <summary>The character's class as the original's CRT tested it (a char above 127 is in no class).</summary>
    bool isClass(char c, int (*test)(int))
    {
        // EB-111 fixed (UB): the original passes a char above 127 as a negative index into the class table.
        return test(static_cast<unsigned char>(c)) != 0;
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

    CString title;
    title.LoadString(IDS_MCEDITOR);
    const auto refuse = [&](const CString& message) { MessageBox(message, title, MB_OK); };

    if (_name.IsEmpty())
    {
        CString message;
        message.LoadString(IDS_PLEASE_ENTER_A_NAME);
        refuse(message);
        return;
    }

    mapPath = _name;

    // Port-only (Redux HD): nor one of the maps Redux HD brings, whose room files are loose.
    if (isGamesMap(GameFiles(settingsDataPath() + "\\"), mapPath.GetString()))
    {
        CString message;
        message.Format(IDS_THE_S_FILE_IS, static_cast<const char*>(mapPath));
        refuse(message);
        return;
    }

    if (_saving && isCampaignName(mapPath))
    {
        CString message;
        message.Format(CAMPAIGNS_NAME, static_cast<const char*>(mapPath));
        refuse(message);
        return;
    }

    if (_saving)
    {
        for (int i = 0; i < mapPath.GetLength(); i++)
        {
            const char c = mapPath[i];

            if (!isClass(c, isdigit) && !isClass(c, isalpha) && c != '_')
            {
                CString message;

                if (isClass(c, isspace))
                {
                    message.LoadString(IDS_SPACES_CANNOT_BE_USED);
                }
                else
                {
                    message.Format(IDS_CS_CANNOT_BE_USED, c);
                }

                refuse(message);
                return;
            }
        }

        if (!isClass(mapPath[0], isalpha))
        {
            CString message;
            message.LoadString(IDS_FILE_NAME_MUST_START_WITH_LETTER);
            refuse(message);
            return;
        }
    }

    if (mapPath.Find(MAP_EXTENSION) == -1)
    {
        mapPath += MAP_EXTENSION;
    }

    if (mapPath.Find(' ') != -1)
    {
        CString message;
        message.LoadString(IDS_SPACES_CANNOT_BE_USED);
        refuse(message);
        return;
    }

    if (mapPath.IsEmpty())
    {
        return;
    }

    mapPath = settingsDataPath() + "\\Data\\Terrain\\" + mapPath;
    CFileFind finder;

    if (!finder.FindFile(mapPath, 0))
    {
        if (_saving)
        {
            CDialog::OnOK();
        }
        else
        {
            CString message;
            message.LoadString(IDS_THE_SPECIFIED_FILE_WAS);
            refuse(message);
        }

        return;
    }

    if (!_saving)
    {
        CDialog::OnOK();
        return;
    }

    CString question;
    question.Format(IDS_OVERWRITE_THE_S_FILE, static_cast<const char*>(_name));

    if (MessageBox(question, title, MB_YESNO) == IDYES)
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
