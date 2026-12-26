#include "stdafx.h"
#include "DistributionDialog.h"
#include "DistributionWrite.h"
#include "DreditorDoc.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorPath.h"
#include "EditorStatusBar.h"
#include "EditorText.h"
#include "MapPack.h"
#include "resource.h"
#include "platform/MCWindows1252.h"

#include <mmsystem.h>

namespace
{
    /// <summary>The kinds of file as the box's list has them: each its words and its files.</summary>
    CString distributionFilter()
    {
        return CString(PACKAGE_KIND) + "|*" + PACKAGE_EXTENSION + "|" + DPK_KIND + "|*" + DPK_EXTENSION + "||";
    }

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
                          distributionFilter(), &parent)
            , _asked(asked)
        {
            add(AuthorGroup, PACKAGE_AUTHOR_LABEL, AuthorBox, asked.author);
            add(VersionGroup, PACKAGE_VERSION_LABEL, VersionBox, asked.version);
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

    /// <summary>Plays the sound a distribution file is done with.</summary>
    void playDistributionSound()
    {
        const CString sound = EditorDataPath() + "\\Data\\Sound\\cmpwin.wav";
        PlaySoundA(sound, nullptr, SND_FILENAME | SND_ASYNC);
    }

    /// <summary>
    /// Asks where map <paramref name="name"/>'s distribution file goes, and writes it when it's Redux HD's own.
    /// </summary>
    /// <returns>The path of the .dpk to write; empty when there's none to.</returns>
    CString askDistributionFile(CWnd& parent, DreditorDoc& document, const CString& name)
    {
        MapPackAsked asked = nextMapPack(name);
        CString file = name + PACKAGE_EXTENSION;
        const CString caption = resourceText(IDS_MCEDITOR);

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

            if (isDpkPath(path))
            {
                const std::optional<CString> why = whyNotDpk(document, name, path);

                if (!why.has_value())
                {
                    return path;
                }

                parent.MessageBox(*why, caption, MB_ICONERROR);
                continue;
            }

            const CWaitCursor wait;
            // The save's pictures may still be being drawn. What kept them from being so is told now: the file is made
            // without them.
            document.finishHdPictures();
            document.tellHdPictures();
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
}

void writeDistributionFile(CWnd& parent, DreditorDoc& document)
{
    // Saved in full first, as Preview is, so the mission FIT the .dpk carries from disk is the map's as it is now, as the
    // save written beside it from the map is (a Quick Save or edits since would leave them apart: a save needing computer
    // units over a FIT without them).
    if (!document.saveChecked())
    {
        return;
    }

    const CString name = distributionNameOf(document);

    if (name.IsEmpty())
    {
        parent.MessageBox(resourceText(IDS_THE_MISSION_MUST_BE), resourceText(IDS_MCEDITOR), MB_ICONERROR);
        return;
    }

    const CString dpk = askDistributionFile(parent, document, name);

    if (dpk.IsEmpty())
    {
        return;
    }

    const CWaitCursor wait;
    // As above.
    document.finishHdPictures();
    document.tellHdPictures();

    // The original played the sound either way.
    if (writeDpk(document, name, dpk))
    {
        playDistributionSound();
    }
    else
    {
        AfxMessageBox(distributionNotWritten(dpk), MB_OK | MB_ICONERROR);
    }
}
