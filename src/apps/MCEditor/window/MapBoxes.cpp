#include "stdafx.h"
#include "window/MapBoxes.h"
#include "EditorFiles.h"
#include "EditorText.h"
#include "GameFiles.h"
#include "MapDelete.h"
#include "MapListText.h"
#include "MapName.h"
#include "MapThumbnail.h"
#include "SaveName.h"
#include "network/MCNameSearch.h"
#include "resource.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/Elements/ElementFormControl.h>

#include <format>
#include <numeric>

namespace
{
    /// <summary>A list's line, in points.</summary>
    constexpr float LINE_HEIGHT = 24.0f;
    /// <summary>The preview's picture ("map:" and a number that goes up with each).</summary>
    constexpr std::string_view MAP_PICTURE = "map:";
    /// <summary>The preview's room, in points (editor.rcss's #open-picture).</summary>
    constexpr float PREVIEW_WIDTH = 220.0f;
    constexpr float PREVIEW_HEIGHT = 180.0f;
    constexpr char MAPS_FOLDER[] = "data\\terrain";
    constexpr char MAP_EXTENSION[] = ".fit";

    // The boxes' elements and what they're for.
    constexpr char SEARCH[] = "open-search";
    constexpr char LIST[] = "open-list";
    constexpr char PICTURE[] = "open-picture";
    constexpr char SIZE_TEXT[] = "open-size";
    constexpr char MISSION[] = "open-mission";
    constexpr char DELETE_MAP[] = "open-delete";
    constexpr char SAVE_LIST[] = "save-list";
    constexpr char SAVE_NAME[] = "save-name";
    constexpr char ACCEPT[] = "ok";

    int ask(const CString& question, UINT style)
    {
        return showMessageBox(question, resourceText(IDS_MCEDITOR), style);
    }

    /// <summary>Asks whether to delete the map maker's map <paramref name="name"/>, and does.</summary>
    /// <returns>Whether it's gone.</returns>
    bool deletedWhenAsked(MapDocument& document, const CString& name)
    {
        CString question;
        question.Format(IDS_DELETE_MISSION_S, static_cast<LPCTSTR>(name));
        return ask(question, MB_YESNO) == IDYES && deleteMap(document.database, name);
    }
}

OpenBox::OpenBox(MapDocument& document) : _document(document), _maps(document.listMaps())
{
}

void OpenBox::opened(Rml::ElementDocument& document)
{
    _shown = &document;
    _list.attach(find(LIST), LIST, [this](size_t line) { return lineOf(line); });
    search(std::string());
    find(SEARCH).Focus();
}

void OpenBox::search(const std::string& typed)
{
    _typed = typed;
    std::vector<MCSearchName> names;
    std::ranges::transform(_maps, std::back_inserter(names),
                           [](const MapListing& map)
                           {
                               return MCSearchName{.Name = MCWindows1252::Utf8Of(map.shown()),
                                                   .Kind = MCWindows1252::Utf8Of(mapSearchText(map).GetString())};
                           });
    const bool isSearching = typed.find_first_not_of(' ') != std::string::npos;

    if (isSearching)
    {
        _found = MCSearchNames(names, typed);
    }
    else
    {
        _found.resize(_maps.size());
        std::iota(_found.begin(), _found.end(), size_t{0});
    }

    _list.setLines(_found.size(), LINE_HEIGHT);
    _list.scrollToTop();
    // What was typed finds a map to open with Enter.
    pick(isSearching && !_found.empty() ? std::optional(_found.front()) : std::nullopt);
}

ScrollThing OpenBox::lineOf(size_t line) const
{
    const MapListing& map = _maps[_found[line]];
    const std::string icon =
        map.match.has_value() ? std::format("<img class=\"icon\" src=\"mission:{}\"/>", *map.match ? 1 : 0) : "";
    return {.classes = _picked == _found[line] ? "line on" : "line",
            .rml =
                std::format("<div class=\"sign\">{}</div><div class=\"wide\">{}</div><div>{}</div><div>{}</div>", icon,
                            uiText(CString(map.shown().c_str())), uiText(mapKindText(map)), uiText(mapOwnerText(map)))};
}

void OpenBox::pick(const std::optional<size_t>& map)
{
    _picked = map;
    const bool isAny = map.has_value();
    const bool hasMission = isAny && _maps[*map].match.has_value();
    _picture = isAny ? mapThumbnail(_maps[*map]) : Thumbnail();
    std::string picture;

    if (!_picture.isEmpty())
    {
        WindowUi::forgetPicture(std::format("{}{}", MAP_PICTURE, _pictures));
        _pictures++;
        // The box before this one may have shown another map's by that name.
        WindowUi::forgetPicture(std::format("{}{}", MAP_PICTURE, _pictures));
        const float scale = _picture.scaleIn(PREVIEW_WIDTH, PREVIEW_HEIGHT, PREVIEW_WIDTH);
        const auto width = static_cast<float>(_picture.size().cx) * scale;
        const auto height = static_cast<float>(_picture.size().cy) * scale;
        picture =
            std::format("<img src=\"{}{}\" style=\"left: {}dp; top: {}dp; width: {}dp; height: {}dp;\"/>", MAP_PICTURE,
                        _pictures, (PREVIEW_WIDTH - width) / 2.0f, (PREVIEW_HEIGHT - height) / 2.0f, width, height);
    }

    find(PICTURE).SetInnerRML(picture);
    find(SIZE_TEXT).SetInnerRML(isAny && _maps[*map].tiles > 0 ? uiText(mapSizeText(_maps[*map])) : std::string());
    find(ACCEPT).SetClass("off", !isAny);
    find(MISSION).SetClass("off", !hasMission);
    find(MISSION).SetClass("on", _opensMission);
    find(DELETE_MAP).SetClass("off", !isAny || !_maps[*map].mayBeDeleted());
    _list.refresh();
}

bool OpenBox::withMission() const
{
    return chosen().match.has_value() && _opensMission;
}

void OpenBox::act(const UiAct& act)
{
    const Rml::EventId id = act.kind;

    if (act.name == SEARCH && id == Rml::EventId::Change)
    {
        search(act.typed);
    }
    else if (act.name == LIST && (id == Rml::EventId::Mousedown || id == Rml::EventId::Dblclick))
    {
        if (const size_t map = _found[wholeNumberOf<size_t>(act.value).value_or(0)];
            id == Rml::EventId::Mousedown && _picked != map)
        {
            pick(map);
        }
        else if (id == Rml::EventId::Dblclick)
        {
            accept();
        }
    }
    else if (id != Rml::EventId::Click)
    {
        return;
    }
    else if (act.name == MISSION)
    {
        _opensMission = !_opensMission;
        find(MISSION).SetClass("on", _opensMission);
    }
    else if (act.name == DELETE_MAP)
    {
        deletePicked();
    }
}

bool OpenBox::key(SDL_Keycode key)
{
    if (key == SDLK_DELETE && _shown->GetContext()->GetFocusElement() != &find(SEARCH))
    {
        deletePicked();
        return true;
    }

    const auto at = _picked.has_value() ? std::ranges::find(_found, *_picked) : _found.end();
    const std::optional<size_t> line =
        pickedByKey(key, at != _found.end() ? std::optional(static_cast<size_t>(at - _found.begin())) : std::nullopt,
                    _found.size());

    if (!line.has_value())
    {
        return false;
    }

    pick(_found[*line]);
    _list.show(*line);
    return true;
}

void OpenBox::accept()
{
    if (_picked.has_value())
    {
        end(true);
    }
}

void OpenBox::deletePicked()
{
    if (!_picked.has_value() || !_maps[*_picked].mayBeDeleted() || !deletedWhenAsked(_document, _maps[*_picked].name))
    {
        return;
    }

    // One the game has too is the game's again.
    _picked.reset();
    _maps = _document.listMaps();
    search(_typed);
}

std::optional<WindowUi::Picture> OpenBox::picture(std::string_view name) const
{
    return name.starts_with(MAP_PICTURE) && !_picture.isEmpty() ? std::optional(pictureOfThumbnail(_picture))
                                                                : std::nullopt;
}

void SaveBox::opened(Rml::ElementDocument& document)
{
    _shown = &document;
    _list.attach(*document.GetElementById(SAVE_LIST), SAVE_LIST,
                 [this](size_t line) -> ScrollThing
                 {
                     return {.classes = _picked == line ? "line on" : "line",
                             .rml = std::format("<div class=\"wide\">{}</div>", uiText(CString(_names[line].c_str())))};
                 });
    Rml::Element& name = *document.GetElementById(SAVE_NAME);
    name.SetAttribute("maxlength", MAP_NAME_LIMIT);
    name.Focus();
    listMaps();
}

void SaveBox::listMaps()
{
    _names = GameFiles(EditorDataPath() + "\\").looseNames(MAPS_FOLDER, MAP_EXTENSION);
    std::erase_if(_names, [](const std::string& name) { return name.contains(WORKING_MARK); });
    _picked.reset();
    _list.setLines(_names.size(), LINE_HEIGHT);
}

void SaveBox::pick(size_t line)
{
    _picked = line;
    _typed = MCWindows1252::Utf8Of(_names[line]);
    _shown->GetElementById(SAVE_NAME)->SetAttribute("value", _typed);
    _list.refresh();
}

void SaveBox::act(const UiAct& act)
{
    const Rml::EventId id = act.kind;

    if (act.name == SAVE_NAME && id == Rml::EventId::Change)
    {
        _typed = act.typed;
    }
    else if (act.name == SAVE_LIST && id == Rml::EventId::Mousedown)
    {
        pick(wholeNumberOf<size_t>(act.value).value_or(0));
    }
    else if (act.name == SAVE_LIST && id == Rml::EventId::Dblclick)
    {
        accept();
    }
}

bool SaveBox::key(SDL_Keycode key)
{
    if (key == SDLK_DELETE && _picked.has_value() &&
        _shown->GetContext()->GetFocusElement() != _shown->GetElementById(SAVE_NAME))
    {
        deletePicked();
        return true;
    }

    const std::optional<size_t> line = pickedByKey(key, _picked, _names.size());

    if (line.has_value())
    {
        pick(*line);
        _list.show(*line);
    }

    return line.has_value();
}

void SaveBox::deletePicked()
{
    if (deletedWhenAsked(_document, _names[*_picked].c_str()))
    {
        _typed.clear();
        _shown->GetElementById(SAVE_NAME)->SetAttribute("value", "");
        listMaps();
    }
}

void SaveBox::accept()
{
    const SaveName name = saveNameOf(shownText(_typed));

    if (name.path.IsEmpty())
    {
        ask(name.refusal, MB_OK);
        return;
    }

    if (name.question.IsEmpty() || ask(name.question, MB_YESNO) == IDYES)
    {
        _path = name.path;
        end(true);
    }
}
