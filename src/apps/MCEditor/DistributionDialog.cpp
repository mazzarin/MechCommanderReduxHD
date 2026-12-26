#include "stdafx.h"
#include "DistributionDialog.h"
#include "DreditorDoc.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorPath.h"
#include "MapPack.h"
#include "resource.h"
#include "platform/MCWindows1252.h"

#include <mmsystem.h>

namespace
{
    const char* const PACKAGE_EXTENSION = ".mcgmap";
    const char* const DPK_EXTENSION = ".dpk";
    const char* const DISTRIBUTION_FILTER = "Redux HD Maps (*.mcgmap)|*.mcgmap|"
                                            "MCX Distribution Files, for the original game (*.dpk)|*.dpk||";
    const char* const AUTHOR_LABEL = "Made by";
    const char* const VERSION_LABEL = "Version";

    /// <summary>What the box has besides a save box's own.</summary>
    enum DistributionControl : DWORD
    {
        AuthorGroup = 1,
        AuthorBox,
        VersionGroup,
        VersionBox,
    };

    CString editorText(const std::string& utf8)
    {
        return MCWindows1252::BytesOf(utf8).value_or(utf8).c_str();
    }

    void addBox(CFileDialog& dialog, DWORD group, const char* label, DWORD box, const std::string& text)
    {
        dialog.StartVisualGroup(group, label);
        dialog.AddEditBox(box, editorText(text));
        dialog.EndVisualGroup();
    }

    std::string textIn(CFileDialog& dialog, DWORD box)
    {
        CString text;
        dialog.GetEditBoxText(box, text);
        return MCWindows1252::Utf8Of(static_cast<LPCTSTR>(text));
    }

    bool endsWith(const CString& path, const CString& extension)
    {
        return path.Right(extension.GetLength()).CompareNoCase(extension) == 0;
    }
}

CString askDistributionFile(CWnd& parent, DreditorDoc& document, const CString& name)
{
    CFileDialog dialog(FALSE, PACKAGE_EXTENSION, name + PACKAGE_EXTENSION,
                       OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_OVERWRITEPROMPT, DISTRIBUTION_FILTER, &parent);
    const MapPackAsked next = nextMapPack(name);
    addBox(dialog, AuthorGroup, AUTHOR_LABEL, AuthorBox, next.author);
    addBox(dialog, VersionGroup, VERSION_LABEL, VersionBox, next.version);
    CString caption;
    caption.LoadString(IDS_MCEDITOR);

    while (dialog.DoModal() == IDOK)
    {
        const CString path = dialog.GetPathName();

        if (endsWith(path, DPK_EXTENSION))
        {
            CFile test;

            if (test.Open(path, CFile::modeCreate | CFile::modeNoTruncate))
            {
                return path;
            }

            parent.MessageBox(path + " can't be written.", caption, MB_ICONERROR);
            continue;
        }

        const CWaitCursor wait;
        // The save's pictures may still be being drawn.
        document.finishHdPictures();
        const auto packed =
            packMap(*document.map, name, {.author = textIn(dialog, AuthorBox), .version = textIn(dialog, VersionBox)},
                    filePath(path));

        if (packed.has_value())
        {
            playDistributionSound();
            return CString();
        }

        parent.MessageBox(editorText(packed.error()), caption, MB_ICONERROR);
    }

    return CString();
}

void playDistributionSound()
{
    const CString sound = EditorDataPath() + "\\Data\\Sound\\cmpwin.wav";
    PlaySoundA(sound, nullptr, SND_FILENAME | SND_ASYNC);
}
