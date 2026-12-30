#include "stdafx.h"
#include "MapDocument.h"
#include "MapDocumentFiles.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "MissionFile.h"
#include "MissionRecovery.h"
#include "OwnScript.h"
#include "QuietSave.h"
#include "resource.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

// Port-only (Redux HD): the document's recovery copies (MissionRecovery.h): the mission kept as it is while it changes, and
// the copy opened again after a crash.

namespace
{
    /// <summary>What the recovery copy of a mission never saved is called.</summary>
    const char* const UNTITLED_MISSION = "Untitled";
    /// <summary>Said of a recovery copy whose text didn't read, so its rows alone were taken.</summary>
    const char* const RECOVERED_FROM_ROWS =
        "Not all of the copy of %s could be read, so its events are missing. Look it over before you save it.";

    /// <summary>
    /// Writes <paramref name="bytes"/> as the file <paramref name="path"/> of a recovery folder, or leaves none there of an
    /// earlier copy.
    /// </summary>
    /// <returns>Whether the file is as it should be.</returns>
    bool keepFile(const CString& path, const std::optional<std::vector<uint8_t>>& bytes)
    {
        return bytes.has_value() ? ReplaceFileBytes(path, *bytes)
                                 : DeleteFileA(path) != FALSE || GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES;
    }
}

bool MapDocument::changedSinceRecoveryCopy() const
{
    return map != nullptr && _changes != 0 && (_changes != _changesInCopy || undoActions.current != _actionInCopy);
}

bool MapDocument::keepRecoveryCopy()
{
    RecoveryCopy copy;
    copy.slot = NextRecoverySlot();
    copy.name = m_strPathName.IsEmpty() ? CString(UNTITLED_MISSION) : mapNameOf(withoutExtension(m_strPathName));
    copy.path = m_strPathName;
    copy.multiplayer = map->isMatchMap();
    copy.notes = readBackNotes.value_or(std::vector<std::string>());
    copy.isScriptLost = isScriptLost;
    const QuietSave quiet;
    RecoveryFolder folder(copy.slot);

    try
    {
        if (!folder.prepare())
        {
            return false;
        }

        // The mission as it is, without a full save's checks: one half made is what a crash would lose.
        DaoDatabase rows;
        rows.Open(EditorDataPath() + "\\" + TEDITOR_FOLDER + "\\" + FITABL_DATABASE);

        if (!writeMap(EditorDataPath() + "\\Data\\Terrain\\" + copy.name, MissionSave::Quick))
        {
            return false;
        }

        // In one transaction, as a save's.
        DaoTransaction transaction(rows);

        if (!writeMission(rows, copy.name, MissionSave::Quick))
        {
            return false;
        }

        transaction.Commit();
        map->keepOrders(MissionSave::Quick);

        // The script that came with a map and that no save has written yet is nowhere else, nor are the orders that couldn't
        // be read, which a save of what opens from this copy writes over.
        if (!map->keepUnreadOrders(missionName()) ||
            !writeMissionText(copy.name, MCMissionText(missionOf(*map), missionText.text)) ||
            !keepFile(ownScriptPath(copy.name), _scriptAsOpened) || !folder.complete(copy))
        {
            return false;
        }
    }
    catch (CException* exception)
    {
        // Said in the status bar by the main window, which tries again.
        exception->Delete();
        return false;
    }

    _changesInCopy = _changes;
    _actionInCopy = undoActions.current;
    _copyKept = true;
    return true;
}

bool MapDocument::offerRecoveryCopy()
{
    std::vector<int32_t> notOpened;

    for (const RecoveryCopy& copy : RecoveryCopies())
    {
        CString question;
        question.Format(IDS_RECOVERY_OFFER, static_cast<LPCTSTR>(copy.name), static_cast<LPCTSTR>(RecoveryTime(copy)));

        if (const int answer = AfxMessageBox(question, MB_YESNO | MB_ICONQUESTION); answer != IDYES)
        {
            // A question that couldn't be shown is no answer.
            if (answer == IDNO && notOpened.empty())
            {
                ForgetRecoveryCopies();
            }

            return false;
        }

        if (openRecoveryCopy(copy))
        {
            // The next copy goes in the place of the one that didn't open, not over this one.
            std::ranges::for_each(notOpened, ForgetRecoveryCopy);
            return true;
        }

        // The copy stays until another mission opens: what kept it from opening may be gone at the next start. The one
        // before it is offered now.
        notOpened.push_back(copy.slot);
        CString message;
        message.Format(IDS_RECOVERY_NOT_OPENED, static_cast<LPCTSTR>(copy.name));
        AfxMessageBox(message, MB_OK | MB_ICONEXCLAMATION);
    }

    return false;
}

bool MapDocument::openRecoveryCopy(const RecoveryCopy& copy)
{
    const CWaitCursor wait;
    FileStamp copied;
    bool isPutWhole = true;

    {
        const RecoveryFolder folder(copy.slot);

        try
        {
            DaoDatabase rows;
            rows.Open(EditorDataPath() + "\\" + TEDITOR_FOLDER + "\\" + FITABL_DATABASE);

            if (!openMap(EditorDataPath() + "\\Data\\Terrain\\" + copy.name + FIT_EXTENSION, copy.multiplayer))
            {
                return false;
            }

            // The text says all of the mission; a copy an earlier version kept has the rows alone. EB-180 fixed: one
            // mistaken event had the rows taken, which have no events, so all of them were lost.
            const std::optional<std::string> text = readMissionText(copy.name);
            copied = FileStamp::of(EditorDataPath() + "\\Data\\Terrain\\" + copy.name + ".elv");
            isPutWhole = text.has_value() && putKeptMission(*map, *text);

            if (!isPutWhole && !map->loadMission(rows, copy.name))
            {
                return false;
            }

            _scriptAsOpened = FileBytes(ownScriptPath(copy.name));
        }
        catch (CException* exception)
        {
            // Said by the caller, as a copy that didn't open.
            exception->Delete();
            return false;
        }
    }

    missionText = {};

    if (!copy.notes.empty())
    {
        readBackNotes = copy.notes;
    }

    isScriptLost = copy.isScriptLost;

    // Under the name it was open by, with its changes not saved yet.
    if (copy.path.IsEmpty())
    {
        CString title;
        title.LoadString(AFX_IDS_UNTITLED);
        SetTitle(title);
    }
    else
    {
        SetTitle(copy.name);

        // A copy of a game folder has its recovery copies too, whose missions are the first folder's: a save asks where.
        if (const CString game = EditorDataPath() + "\\"; copy.path.Left(game.GetLength()).CompareNoCase(game) == 0)
        {
            nameDocument(copy.path);
            // A save writes over the mission's text as it was when the copy was made, and asks about a later one.
            keepOverDiskAsOf(copied);
        }
    }

    if (!isPutWhole)
    {
        CString message;
        message.Format(RECOVERED_FROM_ROWS, static_cast<LPCTSTR>(copy.name));
        AfxMessageBox(message, MB_OK | MB_ICONWARNING);
    }

    SetModifiedFlag(TRUE);
    _copyKept = true;
    return true;
}
