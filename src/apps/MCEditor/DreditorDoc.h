#pragma once

#include "EditorHdPictures.h"
#include "MapDocument.h"

#include <expected>
#include <memory>
#include <string>
#include <vector>

class ObjectCopy;
struct RecoveryCopy;

/// <summary>The mission being edited: <see cref="MapDocument"/> with the editor's windows.</summary>
class DreditorDoc : public MapDocument
{
protected:
    /// <summary>
    /// Creates the object from serialization or a document template: <see cref="dataPath"/> from
    /// <see cref="EditorDataPath"/> (the original's settings, Paths\DataPath), with a trailing backslash.
    /// </summary>
    /// <remarks>0x004476b0.</remarks>
    DreditorDoc();
    DECLARE_DYNCREATE(DreditorDoc)

public:
    /// <summary>
    /// Port-only (Redux HD): the mission was closed, saved or not as the map maker chose, so its recovery copy goes.
    /// </summary>
    ~DreditorDoc() override;
    /// <summary>
    /// Starts a document: after the splash screen (at startup) or with the select tool, opens the mission database and
    /// asks for the solo or the multiplayer editor, then for a new or an existing mission, until one is made or
    /// opened or the choice is cancelled.
    /// </summary>
    /// <returns>Whether a mission was made or opened; when not, the last title and path come back.</returns>
    /// <remarks>0x00447930 (virtual table slot 28). A database that doesn't open ends it after a message.</remarks>
    BOOL OnNewDocument() override;
    /// <summary>
    /// The solo or multiplayer editor's start: at startup, asks for a new or an existing mission; a new one asks for
    /// the map's settings and makes it, an existing one goes through <see cref="chooseMap"/>. Shows the editor's
    /// view when done.
    /// </summary>
    /// <param name="startup">The main window doesn't exist yet: ask new or existing, and show the splash screen.</param>
    /// <returns>Whether a map was made (what the generator returned) or a mission opened.</returns>
    /// <remarks>0x00447ca0.</remarks>
    bool newOrOpen(bool multiplayer, bool startup);
    /// <summary>
    /// File > Open: asks which map to open, and its mission with it or not (<see cref="OpenMapDialog"/>), and whether to
    /// save the changes to the one open (EB-139), and opens it; asks again until one opens if <paramref name="retry"/>. A
    /// map without a mission opens in the editor <paramref name="multiplayer"/> says.
    /// </summary>
    /// <returns>False when the box is cancelled; else true.</returns>
    /// <remarks>0x00448100, and 0x0044cea0, the frame's.</remarks>
    bool chooseMap(bool multiplayer, bool retry);
    /// <summary>Goes back to the select tool, then opens the map.</summary>
    bool openMap(const char* path, bool multiplayer) override;

    /// <summary>
    /// Port-only (Redux HD): what Cut or Copy took last, for Paste, in this map or another opened in the same run; null
    /// before the first.
    /// </summary>
    std::shared_ptr<const ObjectCopy> copiedObjects;

    /// <summary>
    /// Port-only (Redux HD): the map as it is now, as its HD tactical map is drawn from it: what a save would write,
    /// kept in memory; what went wrong otherwise.
    /// </summary>
    std::expected<MCMapPictures::MCMapData, std::string> mapNow();
    /// <summary>
    /// Port-only (Redux HD): whether the mission has changes neither saved nor in the last recovery copy.
    /// </summary>
    bool changedSinceRecoveryCopy() const;
    /// <summary>
    /// Port-only (Redux HD): keeps a copy of the mission to open after a crash (MissionRecovery.h), in place of the
    /// original's autosave (0x0044aa60), which nothing started and which wrote the terrain alone.
    /// </summary>
    /// <returns>Whether it was kept; nothing is said of one that wasn't.</returns>
    bool keepRecoveryCopy();
    /// <summary>
    /// Port-only (Redux HD): at the start, asks whether to open the copy of a mission the editor closed on before it was
    /// saved, and opens it; where it doesn't open, the one before it.
    /// </summary>
    /// <returns>Whether one was opened.</returns>
    bool offerRecoveryCopy();
    /// <summary>
    /// The full save (<see cref="MapDocument::saveAll"/>) under the wait cursor; the status bar says when it's done.
    /// </summary>
    /// <returns>Whether all of it was written.</returns>
    bool saveAll(const CString& path, bool withMission);
    /// <summary>Names the document, putting it on File's recent maps when its file is there.</summary>
    /// <remarks>
    /// Port: the 1998 editor named a map before its first save wrote it (SetPathName(path, TRUE)); MFC's recent files
    /// list now takes only a file that exists (on Windows 7 and later CRecentFileList::Add makes a shell item of it and
    /// throws CInvalidArgException, "Encountered an improper argument.", when it can't), so a new map's save stopped
    /// before writing anything. A save names it once written (EB-140).
    /// </remarks>
    void nameDocument(const CString& path) override;
    /// <summary>Port-only (Redux HD): counts the changes too, for <see cref="changedSinceRecoveryCopy"/>.</summary>
    void SetModifiedFlag(BOOL bModified = TRUE) override;
    /// <summary>
    /// Port-only (Redux HD): asks about the map's changes before it goes; an Events box away for a pick on the map comes
    /// back first, and the map stays.
    /// </summary>
    BOOL SaveModified() override;
    /// <summary>Port-only (Redux HD): writes the saved maps' pictures drawn by now.</summary>
    void writeHdPictures();
    /// <summary>
    /// Port-only (Redux HD): waits for the saved maps' pictures, for what takes them from the disk, saying so in the status
    /// bar.
    /// </summary>
    void finishHdPictures();
    /// <summary>
    /// Port-only (Redux HD): the editor closes: the saved maps' pictures are written first, and what went wrong told.
    /// </summary>
    void OnCloseDocument() override;
    /// <summary>
    /// Port-only (Redux HD): says in the status bar that a saved map's pictures are drawn, and warns of what kept one from
    /// being so, and of the marks they leave out.
    /// </summary>
    void tellHdPictures();
    /// <summary>
    /// Saves the map and its mission under <paramref name="lpszPathName"/>, which becomes the document's path once saved.
    /// </summary>
    /// <remarks>0x00448670 (virtual table slot 30).</remarks>
    BOOL OnSaveDocument(LPCTSTR lpszPathName) override;
    /// <summary>
    /// MFC's DoSave with the editor's <see cref="SaveDialog"/> in place of the file dialog: without
    /// <paramref name="lpszPathName"/>, asks for the name; then saves, deleting a new file that failed to save (never
    /// one that was there before, EB-140).
    /// </summary>
    /// <remarks>0x0044d6b0 (virtual table slot 38).</remarks>
    BOOL DoSave(LPCTSTR lpszPathName, BOOL bReplace = TRUE) override;
    /// <summary>
    /// File > Save: checks the mission (EditorMap::checkMission), then saves it under the document's path or, for a
    /// map not yet saved, the name <see cref="SaveDialog"/> asks for.
    /// </summary>
    /// <returns>Port-only: whether it was saved (Mission > Preview in Redux HD opens it only then).</returns>
    /// <remarks>The body of OnFileSave (ON_COMMAND(ID_FILE_SAVE)).</remarks>
    bool saveChecked();

private:
    /// <summary>The map is about to be replaced: the tactical map and the views' open dialog boxes let go of it.</summary>
    void letGoOfMap() override;
    void forgetRecoveryCopies() override;
    void showEditor(bool multiplayer) override;
    /// <summary>
    /// Opens <paramref name="chosen"/> under a wait cursor and, before the main window, the splash screen.
    /// </summary>
    bool openChosen(const MapListing& chosen, bool multiplayer, bool withMission);
    /// <summary>
    /// Port-only (Redux HD): has the map's own Redux HD briefing map and minimap drawn beside its 1998 pictures, from the
    /// files the save has just written beside <paramref name="base"/> (<see cref="OwnPictures"/>). The save doesn't wait
    /// for them.
    /// </summary>
    void drawHdPictures(const CString& base) override;
    /// <summary>Opens <paramref name="copy"/>, its changes not saved yet.</summary>
    /// <returns>Whether it opened; the caller says so when it didn't.</returns>
    bool openRecoveryCopy(const RecoveryCopy& copy);

    /// <summary>Draws the saved maps' own HD pictures.</summary>
    OwnPictures _ownPictures;
    /// <summary>What the status bar said of the last save, said again once its pictures are drawn.</summary>
    CString _savedText;
    /// <summary>They have been drawn since, and the status bar hasn't said it again yet.</summary>
    bool _picturesDone = false;
    /// <summary>The changes since the mission was opened or saved, and those the last recovery copy has.</summary>
    int32_t _changes = 0;
    int32_t _changesInCopy = 0;
    /// <summary>The undo list's current action when that copy was kept: an undo or redo is a change too.</summary>
    int32_t _actionInCopy = -1;
    /// <summary>This mission has a recovery copy, which goes when the mission closes.</summary>
    bool _copyKept = false;

protected:
    /// <summary>Handles ON_COMMAND(ID_QUICK_SAVE).</summary>
    afx_msg void OnQuickSave();

    /// <summary>Handles ON_COMMAND(ID_FILE_SAVE).</summary>
    afx_msg void OnFileSave();

    /// <summary>Handles ON_COMMAND(ID_FILE_SAVE_AS).</summary>
    afx_msg void OnFileSaveAs();

    /// <summary>Handles ON_COMMAND(ID_FILE_SAVE_MAP_ONLY).</summary>
    afx_msg void OnFileSaveMapOnly();

    DECLARE_MESSAGE_MAP()
};
