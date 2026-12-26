#pragma once

#include "EditorHdPictures.h"
#include "MapDocument.h"

// Port-only (Redux HD): the document of the editor's window on the systems without MFC, as DreditorDoc is Windows'.

/// <summary>What the document tells the window it's shown in, and asks of it.</summary>
class WindowDocumentOwner
{
public:
    virtual ~WindowDocumentOwner() = default;
    /// <summary>Shows <paramref name="text"/> in the status bar until another; empty for the usual one.</summary>
    virtual void showStatus(const CString& text) = 0;
    /// <summary>The map is going: nothing keeps a part of it.</summary>
    virtual void mapGoes() = 0;
    /// <summary>A map is open: a match's or a solo mission's shows.</summary>
    virtual void mapOpened(bool isMatch) = 0;
    /// <summary>The open map's file is <paramref name="file"/>: it was opened from there or saved to it.</summary>
    virtual void mapNamed(const std::filesystem::path& file) = 0;
    /// <summary>Asks what to save the map as, in the Save box.</summary>
    virtual std::optional<CString> askPath() = 0;
};

class WindowDocument final : public MapDocument
{
public:
    explicit WindowDocument(WindowDocumentOwner& owner) : _owner(owner) {}

    /// <summary>
    /// Makes a new map in the place of the one open, for a match when <paramref name="isMatch"/>; File > New's, once its
    /// boxes are answered.
    /// </summary>
    /// <returns>Whether there is one; what's wrong has been said.</returns>
    bool makeNew(bool isMatch, const NewMapSettings& settings);
    /// <summary>
    /// Opens a map of the Open box's list, with its mission or without; one that has none for a match when
    /// <paramref name="isMatch"/>.
    /// </summary>
    /// <returns>Whether it's open; what's wrong has been said.</returns>
    bool openChosen(const MapListing& chosen, bool withMission, bool isMatch);
    /// <summary>Opens the map <paramref name="name"/> with its mission: a recent one.</summary>
    /// <returns>Whether it's open; what's wrong has been said.</returns>
    bool openNamed(const CString& name);
    /// <summary>
    /// At the start, asks whether to open the copy kept of a mission the editor closed on before it was saved, and does.
    /// </summary>
    /// <returns>Whether one is open.</returns>
    bool openRecovered();
    /// <summary>Asks whether to save what has changed, before the map goes.</summary>
    /// <returns>Whether it may go.</returns>
    bool mayGo();
    /// <summary>File > Save, Save As and Save Map Only.</summary>
    bool save() { return saveChecked(asker()); }
    bool saveAs() { return saveChecked(asker(), true); }
    bool saveGround() { return saveMapOnly(asker()); }
    /// <summary>
    /// To call as the window waits: writes the saved maps' Redux HD pictures as they're drawn, and says what of them
    /// couldn't be.
    /// </summary>
    void tick();
    /// <summary>Waits for the pictures still being drawn, before the window closes.</summary>
    void finishPictures();
    /// <summary>The map's name for the window's title; the usual one for a map without.</summary>
    CString shownName() const;

    bool saveAll(const CString& path, bool withMission) override;
    void nameDocument(const CString& path) override;

private:
    AskPath asker();
    void letGoOfMap() override;
    void showEditor(bool multiplayer) override { _owner.mapOpened(multiplayer); }
    void drawHdPictures(const CString& base) override;
    void forgetRecoveryCopies() override;
    void tellOfPictures();

    WindowDocumentOwner& _owner;
    OwnPictures _pictures;
    /// <summary>What the status bar says of the last save.</summary>
    CString _savedText;
};
