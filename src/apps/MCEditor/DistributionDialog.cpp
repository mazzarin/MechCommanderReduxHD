#include "stdafx.h"
#include "DistributionDialog.h"
#include "DreditorDoc.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorPath.h"
#include "EditorStatusBar.h"
#include "MapPack.h"
#include "OwnScript.h"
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

    /// <summary>
    /// The save box for a distribution file, with who made the map and its version, which are read as it closes: Windows
    /// empties its fields then.
    /// </summary>
    class DistributionBox : public CFileDialog
    {
    public:
        /// <summary>One that proposes <paramref name="file"/> and <paramref name="asked"/>, which it changes.</summary>
        DistributionBox(CWnd& parent, const CString& file, MapPackAsked& asked)
            : CFileDialog(FALSE, PACKAGE_EXTENSION, file, OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_OVERWRITEPROMPT,
                          DISTRIBUTION_FILTER, &parent)
            , _asked(asked)
        {
            add(AuthorGroup, AUTHOR_LABEL, AuthorBox, asked.author);
            add(VersionGroup, VERSION_LABEL, VersionBox, asked.version);
        }

    protected:
        BOOL OnFileNameOK() override
        {
            _asked = {.author = textIn(AuthorBox), .version = textIn(VersionBox)};
            return CFileDialog::OnFileNameOK();
        }

    private:
        void add(DWORD group, const char* label, DWORD box, const std::string& text)
        {
            StartVisualGroup(group, label);
            AddEditBox(box, editorText(text));
            EndVisualGroup();
        }

        std::string textIn(DWORD box)
        {
            CString text;
            GetEditBoxText(box, text);
            return MCWindows1252::Utf8Of(static_cast<LPCTSTR>(text));
        }

        MapPackAsked& _asked;
    };

    bool endsWith(const CString& path, const CString& extension)
    {
        return path.Right(extension.GetLength()).CompareNoCase(extension) == 0;
    }
}

CString askDistributionFile(CWnd& parent, DreditorDoc& document, const CString& name)
{
    MapPackAsked asked = nextMapPack(name);
    CString file = name + PACKAGE_EXTENSION;
    CString caption;
    caption.LoadString(IDS_MCEDITOR);

    for (;;)
    {
        // A new one each time, with what the last one had.
        DistributionBox dialog(parent, file, asked);

        if (dialog.DoModal() != IDOK)
        {
            return CString();
        }

        const CString path = dialog.GetPathName();
        file = dialog.GetFileName();

        if (endsWith(path, DPK_EXTENSION))
        {
            if (const auto scripts = unitScriptsToPack(*document.map, name); !scripts.has_value())
            {
                parent.MessageBox(editorText(scripts.error()), caption, MB_ICONERROR);
                continue;
            }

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
        const auto packed = packMap(*document.map, name, asked, filePath(path));

        if (packed.has_value())
        {
            showStatus("Wrote " + file + ".");
            playDistributionSound();
            return CString();
        }

        parent.MessageBox(editorText(packed.error()), caption, MB_ICONERROR);
    }
}

void playDistributionSound()
{
    const CString sound = EditorDataPath() + "\\Data\\Sound\\cmpwin.wav";
    PlaySoundA(sound, nullptr, SND_FILENAME | SND_ASYNC);
}

void tellDistributionFile(const CString& path, bool isWritten)
{
    if (isWritten)
    {
        playDistributionSound();
        return;
    }

    AfxMessageBox("Couldn't write " + path + ".", MB_OK | MB_ICONERROR);
}
