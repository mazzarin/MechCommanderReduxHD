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

#include <filesystem>
#include <system_error>

#include <mmsystem.h>

namespace
{
    /// <summary>The kinds of file as the box's list has them: each its words and its files.</summary>
    CString distributionFilter(bool canBeDpk)
    {
        const CString package = CString(PACKAGE_KIND) + "|*" + PACKAGE_EXTENSION + "|";
        return canBeDpk ? package + DPK_KIND + "|*" + DPK_EXTENSION + "||" : package + "|";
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
        DistributionBox(CWnd& parent, const CString& file, bool canBeDpk, MapPackAsked& asked)
            : CFileDialog(FALSE, PACKAGE_EXTENSION, file, OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_OVERWRITEPROMPT,
                          distributionFilter(canBeDpk), &parent)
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

    /// <summary>Asks whether <paramref name="file"/> may go where it's at <paramref name="path"/>, if it's there.</summary>
    bool mayReplace(CWnd& parent, const CString& path, const CString& file)
    {
        std::error_code error;

        if (!std::filesystem::exists(filePath(path), error))
        {
            return true;
        }

        CString question;
        question.Format(IDS_REPLACE_FILE, static_cast<LPCTSTR>(file));
        return parent.MessageBox(question, resourceText(IDS_MCEDITOR), MB_YESNO | MB_ICONWARNING) == IDYES;
    }
}

std::optional<CString> askDistributionFile(CWnd& parent, const CString& name, bool canBeDpk,
                                           const WriteDistribution& write)
{
    MapPackAsked asked = nextMapPack(name);
    CString file = name + PACKAGE_EXTENSION;

    for (;;)
    {
        // A new one each time, with what the last one had.
        DistributionBox dialog(parent, file, canBeDpk, asked);

        if (dialog.DoModal() != IDOK)
        {
            return std::nullopt;
        }

        CString path = dialog.GetPathName();
        file = dialog.GetFileName();

        // Another ending typed after the name is a part of it.
        if (!canBeDpk && dialog.GetFileExt().CompareNoCase(&PACKAGE_EXTENSION[1]) != 0)
        {
            path += PACKAGE_EXTENSION;
            file += PACKAGE_EXTENSION;

            // The box asked about the name as it was typed.
            if (!mayReplace(parent, path, file))
            {
                continue;
            }
        }

        const std::expected<void, CString> written = write(path, asked);

        if (written.has_value())
        {
            showStatus("Wrote " + file + ".");
            playDistributionSound();
            return path;
        }

        if (!written.error().IsEmpty())
        {
            parent.MessageBox(written.error(), resourceText(IDS_MCEDITOR), MB_ICONERROR);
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

    static_cast<void>(askDistributionFile(
        parent, name, true,
        [&](const CString& path, const MapPackAsked& asked) -> std::expected<void, CString>
        {
            const bool isDpk = isDpkPath(path);

            if (const std::optional<CString> why = isDpk ? whyNotDpk(document, name, path) : std::nullopt;
                why.has_value())
            {
                return std::unexpected(*why);
            }

            const CWaitCursor wait;
            // The save's pictures may still be being drawn. What kept them from being so is told now: the file is made
            // without them.
            document.finishHdPictures();
            document.tellHdPictures();

            if (isDpk)
            {
                return writeDpk(document, name, path) ? std::expected<void, CString>()
                                                      : std::unexpected(distributionNotWritten(path));
            }

            const auto packed = packMap(*document.map, name, asked, filePath(path));
            return packed.has_value() ? std::expected<void, CString>() : std::unexpected(editorText(packed.error()));
        }));
}
