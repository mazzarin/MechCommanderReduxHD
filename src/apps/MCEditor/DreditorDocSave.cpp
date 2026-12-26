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
        AfxMessageBox(pictureNewsText(news), MB_OK | MB_ICONWARNING, 0);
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
    return saveUnder(lpszPathName) ? TRUE : FALSE;
}

std::optional<CString> DreditorDoc::askPath()
{
    SaveDialog dialog(&database, true);
    return dialog.DoModal() == IDOK ? std::optional(dialog.mapPath) : std::nullopt;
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
    return MapDocument::saveChecked([this] { return askPath(); });
}

void DreditorDoc::OnFileSave()
{
    saveChecked();
}

void DreditorDoc::OnFileSaveAs()
{
    MapDocument::saveChecked([this] { return askPath(); }, true);
}

void DreditorDoc::OnFileSaveMapOnly()
{
    saveMapOnly([this] { return askPath(); });
}
