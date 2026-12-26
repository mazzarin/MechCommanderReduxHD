#include "stdafx.h"
#include "DreditorDoc.h"
#include "MapDocumentFiles.h"
#include "DialogTheme.h"
#include "EditorFiles.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorHdPictures.h"
#include "EditorPalette.h"
#include "EditorStatusBar.h"
#include "MissionFile.h"
#include "MissionRecovery.h"
#include "ObjectLibrary.h"
#include "SaveDialog.h"
#include "TileLibrary.h"
#include "ai/move.h"
#include "resource.h"

#include <memory>
#include <span>
#include <vector>

// The document's saves (0x00448670, 0x0044d110-0x0044d950): the save commands, the recovery copy and the saved maps' HD
// pictures. MapDocumentSave.cpp has what they write.

namespace
{
    /// <summary>Port-only (Redux HD): what the recovery copy of a mission never saved is called.</summary>
    const char* const UNTITLED_MISSION = "Untitled";
    /// <summary>Port-only (Redux HD): said of a recovery copy whose text didn't read, so its rows alone were taken.</summary>
    const char* const RECOVERED_FROM_ROWS =
        "Not all of the copy of %s could be read, so its events are missing. Look it over before you save it.";
    /// <summary>
    /// Port-only (Redux HD): what the status bar and a message say of a saved map's Redux HD pictures.
    /// </summary>
    const char* const HD_PICTURES_DRAWING = "Drawing the Redux HD briefing map and minimap...";
    const char* const HD_PICTURES_FAILED = "The Redux HD briefing map and minimap of %s weren't drawn: %s";
    const char* const HD_MARKS_LEFT_OUT = "The Redux HD briefing map of %s was saved without these marks. Marks that "
                                          "overlap or pass the map's edge can't "
                                          "be drawn.\n%s";

    /// <summary>The packets of a packet file that holds them as they are, from the file's bytes.</summary>
    std::vector<std::vector<uint8_t>> packetsOf(std::span<const uint8_t> bytes)
    {
        // The magic and the table's end, then where each packet begins.
        constexpr size_t TABLE_START = 8;
        const auto offsetAt = [&](size_t at)
        {
            uint32_t offset = 0;
            std::memcpy(&offset, &bytes[at], sizeof(offset));
            return static_cast<size_t>(offset);
        };

        std::vector<std::vector<uint8_t>> packets;

        if (bytes.size() < TABLE_START)
        {
            return packets;
        }

        const size_t tableEnd = (std::min)(offsetAt(sizeof(uint32_t)), bytes.size());

        for (size_t at = TABLE_START; at + sizeof(uint32_t) <= tableEnd; at += sizeof(uint32_t))
        {
            const size_t next = at + sizeof(uint32_t);
            const size_t end = next < tableEnd ? (std::min)(offsetAt(next), bytes.size()) : bytes.size();
            const size_t begin = (std::min)(offsetAt(at), end);
            packets.emplace_back(bytes.begin() + static_cast<ptrdiff_t>(begin),
                                 bytes.begin() + static_cast<ptrdiff_t>(end));
        }

        return packets;
    }

}

std::expected<MCMapPictures::MCMapData, std::string> DreditorDoc::mapNow()
{
    // What's said of a missing template.fit is for a save.
    const QuietSave quiet;
    MapFileBytes files;
    files.gTiles = tileSetStringOffset == GTILES_OFFSET;
    files.elv = bytesWritten([this](CArchive& archive, CFile&) { return map->writeElevations(archive); });
    files.objectBlocks =
        packetsOf(bytesWritten([this](CArchive& archive, CFile& file) { return map->writeObjects(archive, file); }));

    if (movementNow() == nullptr)
    {
        return std::unexpected(std::string("the map's movement map can't be made"));
    }

    CMemFile datFile(MEMORY_FILE_GROWTH);
    _movement->write(&datFile);
    files.dat = bytesOf(datFile);
    return mapDataOf(files, objectTypesPath);
}

bool DreditorDoc::changedSinceRecoveryCopy() const
{
    return map != nullptr && _changes != 0 && (_changes != _changesInCopy || undoActions.current != _actionInCopy);
}

bool DreditorDoc::keepRecoveryCopy()
{
    RecoveryCopy copy;
    copy.slot = NextRecoverySlot();
    copy.name = m_strPathName.IsEmpty() ? CString(UNTITLED_MISSION) : mapNameOf(withoutExtension(m_strPathName));
    copy.path = m_strPathName;
    copy.multiplayer = map->isMatchMap();
    copy.notes = readBackNotes.value_or(std::vector<std::string>());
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

        if (!writeMap(EditorDataPath() + "\\Data\\Terrain\\" + copy.name))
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

        if (!writeMissionText(copy.name, MCMissionText(missionOf(*map), missionText.text)) || !folder.complete(copy))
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

bool DreditorDoc::offerRecoveryCopy()
{
    std::vector<int32_t> notOpened;

    for (const RecoveryCopy& copy : RecoveryCopies())
    {
        CString question;
        question.Format(IDS_RECOVERY_OFFER, static_cast<LPCTSTR>(copy.name), static_cast<LPCTSTR>(RecoveryTime(copy)));

        if (AfxMessageBox(question, MB_YESNO | MB_ICONQUESTION) != IDYES)
        {
            if (notOpened.empty())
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

bool DreditorDoc::openRecoveryCopy(const RecoveryCopy& copy)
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

void DreditorDoc::SetModifiedFlag(BOOL bModified)
{
    MapDocument::SetModifiedFlag(bModified);
    _changes = bModified != FALSE ? _changes + 1 : 0;

    // The count starts again, so the last copy's says nothing of it.
    if (bModified == FALSE)
    {
        _changesInCopy = 0;
        _actionInCopy = -1;
    }
}

bool DreditorDoc::saveAll(const CString& path, bool withMission)
{
    // Original behaviour (EB-113): the wait cursor is ended only when the save succeeds.
    BeginWaitCursor();
    // The save before's pictures may still be drawing: nothing says "Saved" once a later one is refused.
    _savedText.Empty();
    _picturesDone = false;

    if (!MapDocument::saveAll(path, withMission))
    {
        return false;
    }

    // Port-only (Redux HD): said in the status bar, where the original's message box had to be answered after every save.
    _savedText.Format(IDS_MISSION_SUCCESSFULLY_SAVED, static_cast<LPCTSTR>(mapNameOf(withoutExtension(path))));
    showStatus(_ownPictures.isBusy() ? _savedText + " " + HD_PICTURES_DRAWING : _savedText);
    EndWaitCursor();
    return true;
}

void DreditorDoc::drawHdPictures(const CString& base)
{
    // Port-only (Redux HD): drawn from the files just written; a map they can't be drawn for still saves.
    _ownPictures.draw(base, objectTypesPath, tileTablePath(), tileSetStringOffset == GTILES_OFFSET, map->briefingMarks);
}

void DreditorDoc::writeHdPictures()
{
    if (!_ownPictures.isBusy())
    {
        return;
    }

    _ownPictures.writeDrawn();
    _picturesDone = !_ownPictures.isBusy();
}

void DreditorDoc::finishHdPictures()
{
    if (!_ownPictures.isBusy())
    {
        return;
    }

    const CWaitCursor wait;
    showStatus(HD_PICTURES_DRAWING);
    _ownPictures.finish();
    showIdleStatus();
}

void DreditorDoc::OnCloseDocument()
{
    finishHdPictures();
    tellHdPictures();
    CDocument::OnCloseDocument();
}

void DreditorDoc::tellHdPictures()
{
    // The status bar says they're being drawn. Its text may be a tool's while they are: a pick's on the map tells what to
    // click.
    if (_picturesDone)
    {
        _picturesDone = false;

        if (_savedText.IsEmpty())
        {
            showIdleStatus();
        }
        else
        {
            showStatus(_savedText);
        }
    }

    for (const OwnPictures::News& news : _ownPictures.takeNews())
    {
        const CString name = mapNameOf(news.base.c_str());
        CString message;

        if (!news.failure.empty())
        {
            message.Format(HD_PICTURES_FAILED, static_cast<LPCTSTR>(name), news.failure.c_str());
        }
        else
        {
            CString marks;

            for (const std::string& mark : news.leftOut)
            {
                marks += "\n";
                marks += mark.c_str();
            }

            message.Format(HD_MARKS_LEFT_OUT, static_cast<LPCTSTR>(name), static_cast<LPCTSTR>(marks));
        }

        AfxMessageBox(message, MB_OK | MB_ICONWARNING, 0);
    }
}

void DreditorDoc::nameDocument(const CString& path)
{
    MapDocument::nameDocument(path);

    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES)
    {
        AfxGetApp()->AddToRecentFileList(path);
    }
}

BOOL DreditorDoc::OnSaveDocument(LPCTSTR lpszPathName)
{
    const CString path = lpszPathName;

    if (!saveAll(path, true))
    {
        return FALSE;
    }

    // EB-140 fixed: the original names the document before it saves too, so after a save that was refused or failed the
    // next one went over the map of that name without asking.
    nameDocument(path);
    return TRUE;
}

BOOL DreditorDoc::DoSave(LPCTSTR lpszPathName, BOOL bReplace)
{
    CString newName = lpszPathName;

    if (newName.IsEmpty())
    {
        // MFC's DoSave proposes a name from the title; the editor's dialog doesn't take it.
        CDocTemplate* docTemplate = GetDocTemplate();
        newName = m_strPathName;

        if (bReplace && newName.IsEmpty())
        {
            newName = m_strTitle;

            if (const int bad = newName.FindOneOf(" #%;/\\"); bad != -1)
            {
                newName.ReleaseBuffer(bad);
            }

            CString extension;

            if (docTemplate->GetDocString(extension, CDocTemplate::filterExt) && !extension.IsEmpty())
            {
                newName += extension;
            }
        }

        SaveDialog dialog(&database, true);

        if (dialog.DoModal() != IDOK)
        {
            return FALSE;
        }

        newName = dialog.mapPath;
    }

    CWaitCursor wait;
    const bool isNewFile = GetFileAttributesA(newName) == INVALID_FILE_ATTRIBUTES;

    if (!OnSaveDocument(newName))
    {
        if (lpszPathName == nullptr && isNewFile)
        {
            // MFC's DoSave: a new file that failed to save is deleted. EB-140 fixed: the original deletes the map it was
            // told to save over too, even when the mission was refused before anything was written.
            try
            {
                CFile::Remove(newName);
            }
            catch (CException* exception)
            {
                exception->Delete();
            }
        }

        return FALSE;
    }

    if (bReplace)
    {
        nameDocument(newName);
    }

    return TRUE;
}

void DreditorDoc::OnQuickSave()
{
    CString path = m_strPathName;

    if (path.IsEmpty())
    {
        SaveDialog dialog(&database, true);

        if (dialog.DoModal() == IDCANCEL)
        {
            return;
        }

        path = dialog.mapPath;
    }

    // Port-only (Redux HD): a Quick Save, which writes no mission FIT; a match map's save keeps the needs its last full
    // save wrote, so its match plays the mission saved, not looking there for units it hasn't (MultiMap::writeSave).
    // Checked first as a full save is, which also makes a new map's folders.
    if (saveWhole(path, true, MissionSave::Quick))
    {
        nameDocument(path);
        // EB-138 fixed: the original does this after a refused or failed save too (saveAll).
        SetModifiedFlag(FALSE);
        ForgetRecoveryCopies();
    }
}

bool DreditorDoc::saveChecked()
{
    if (!checkMission(CString()))
    {
        return false;
    }

    if (!m_strPathName.IsEmpty())
    {
        return OnSaveDocument(m_strPathName) != FALSE;
    }

    // Original behaviour: the mission is checked a second time.
    if (!checkMission(CString()))
    {
        return false;
    }

    SaveDialog dialog(&database, true);

    if (dialog.DoModal() != IDOK)
    {
        forgetOrdersToClear();
        return false;
    }

    return OnSaveDocument(dialog.mapPath) != FALSE;
}

void DreditorDoc::OnFileSave()
{
    saveChecked();
}

void DreditorDoc::OnFileSaveAs()
{
    if (!checkMission(CString()))
    {
        return;
    }

    SaveDialog dialog(&database, true);

    if (dialog.DoModal() == IDOK)
    {
        OnSaveDocument(dialog.mapPath);
    }
    else
    {
        forgetOrdersToClear();
    }
}

void DreditorDoc::OnFileSaveMapOnly()
{
    CString path = m_strPathName;

    if (path.IsEmpty())
    {
        SaveDialog dialog(&database, true);

        if (dialog.DoModal() != IDOK)
        {
            return;
        }

        path = dialog.mapPath;
    }

    if (saveAll(path, false))
    {
        nameDocument(path);
    }
    else
    {
        CString message;
        message.LoadString(AFX_IDP_FAILED_TO_SAVE_DOC);
        CString caption;
        caption.LoadString(MESSAGE_CAPTION);
        showMessageBox(message, caption, MB_OK);
    }
}
