#include "stdafx.h"
#include "window/WindowDocument.h"
#include "EditorMap.h"
#include "EditorText.h"
#include "MapDocumentFiles.h"
#include "TileLibrary.h"
#include "resource.h"

namespace
{
    /// <summary>MFC's question of a document with changes.</summary>
    constexpr char SAVE_CHANGES[] = "Save changes to %s?";
}

MapDocument::AskPath WindowDocument::asker()
{
    return [this] { return _owner.askPath(); };
}

CString WindowDocument::shownName() const
{
    // One without files of its own yet, as one of the game's, has only a title.
    const CString name = missionName();
    return name.IsEmpty() ? GetTitle() : name;
}

bool WindowDocument::openChosen(const MapListing& chosen, bool withMission)
{
    // A map without a mission opens as a solo one, as Windows' editor has it from its first box.
    const bool isMatch = chosen.match.value_or(false);
    const bool opened =
        withMission ? openMission(chosen.name, isMatch, chosen.room) : openMapAlone(chosen.name, isMatch);

    if (opened)
    {
        tellOfHiddenObjects();
    }

    return opened;
}

bool WindowDocument::mayGo()
{
    if (map == nullptr || !IsModified())
    {
        return true;
    }

    CString question;
    question.Format(SAVE_CHANGES, static_cast<LPCTSTR>(shownName()));

    switch (showMessageBox(question, resourceText(IDS_MCEDITOR), MB_YESNOCANCEL | MB_ICONWARNING))
    {
        case IDYES:
            return save();
        case IDNO:
            return true;
        default:
            return false;
    }
}

bool WindowDocument::saveAll(const CString& path, bool withMission)
{
    // The save before's pictures may still be drawing: nothing says "Saved" once a later one is refused.
    _savedText.Empty();

    if (!MapDocument::saveAll(path, withMission))
    {
        return false;
    }

    _savedText.Format(IDS_MISSION_SUCCESSFULLY_SAVED, static_cast<LPCTSTR>(mapNameOf(withoutExtension(path))));
    _owner.showStatus(_pictures.isBusy() ? _savedText + " " + HD_PICTURES_DRAWING : _savedText);
    return true;
}

void WindowDocument::letGoOfMap()
{
    MapDocument::letGoOfMap();
    // What was said of the map before ("Saved ...") goes with it.
    _savedText.Empty();
    _owner.showStatus(CString());
    _owner.mapGoes();
}

void WindowDocument::drawHdPictures(const CString& base)
{
    _pictures.draw(base, objectTypesPath, tileTablePath(), tileSetStringOffset == GTILES_OFFSET, map->briefingMarks);
}

void WindowDocument::tellOfPictures()
{
    for (const OwnPictures::News& news : _pictures.takeNews())
    {
        AfxMessageBox(pictureNewsText(news), MB_OK | MB_ICONWARNING);
    }
}

void WindowDocument::tick()
{
    if (_pictures.isBusy())
    {
        _pictures.writeDrawn();

        if (!_pictures.isBusy())
        {
            _owner.showStatus(_savedText);
        }
    }

    tellOfPictures();
}

void WindowDocument::finishPictures()
{
    _pictures.finish();
    tellOfPictures();
}
