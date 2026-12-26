#include "stdafx.h"
#include "window/MainWindow.h"
#include "EditorFiles.h"
#include "EditorPath.h"
#include "EditorText.h"
#include "IconPaths.h"
#include "MultiMap.h"
#include "ThemeColors.h"
#include "resource.h"
#include "window/MissionBoxes.h"

#include "network/MCMapProblems.h"

#include <cmath>
#include <format>

// The window's parts: their places, the menus and tool bars, the status bar, the popup menu and the tips.

namespace
{
    /// <summary>The tool bars' commands, as Windows' has them; 0 is a line between two groups.</summary>
    constexpr uint32_t STANDARD_COMMANDS[] = {
        ID_FILE_NEW,       ID_FILE_OPEN, ID_FILE_SAVE, 0, ID_UNDO, ID_REDO, 0, IDS_ASSIGN_A_SPECIFIC_HEIGHT,
        ID_VIEW_GRIDLINES,
    };

    constexpr uint32_t TOOL_COMMANDS[] = {
        ID_TOOLS_SELECT,
        ID_TOOLS_SELECT_AREA,
        ID_TOOLS_DRAG_VIEW,
        ID_TOOLS_ZOOM_IN,
        ID_TOOLS_ZOOM_OUT,
        0,
        ID_TOOLS_SPRAY_TREES,
        ID_TOOLS_ERASE,
        ID_TOOLS_ROTATE,
        0,
        ID_TOOLS_RAISE_VERTEX,
        ID_TOOLS_LOWER_VERTEX,
        ID_TOOLS_MAKE_HILLY,
        ID_TOOLS_FLATTEN,
        0,
        ID_TOOLS_LINK_BUILDINGS,
        ID_TOOLS_UNLINK_BUILDINGS,
        ID_TOOLS_DAMAGE,
        ID_TOOLS_REPAIR,
    };

    /// <summary>A pane or bar the View menu shows and hides: its command and its element.</summary>
    struct Pane
    {
        uint32_t command;
        const char* id;
    };

    constexpr Pane PANES[] = {
        {ID_VIEW_TACTICAL_MAP, "tactical"}, {ID_VIEW_MAP_FEATURES_PALETTE, "features"}, {ID_VIEW_PROBLEMS, "problems"},
        {ID_VIEW_MAIN_TOOLBAR, "main-bar"}, {ID_VIEW_STANDARD_TOOLBAR, "standard-bar"},
    };

    constexpr char HIDDEN[] = "hidden";
    constexpr char TIP[] = "tip";

    /// <summary>The map makers' maps, in the game's folder.</summary>
    constexpr char MAPS_FOLDER[] = "\\Data\\Terrain";

    /// <summary>How long the map's problems wait for the edits to stop, in milliseconds.</summary>
    constexpr uint64_t PROBLEMS_DELAY = 600;
    /// <summary>How long the pointer rests on a button before its tip shows, in milliseconds.</summary>
    constexpr uint64_t TIP_DELAY = 500;
    /// <summary>How far under the pointer a tip is, in points.</summary>
    constexpr float TIP_DISTANCE = 18.0f;
    /// <summary>The smallest a scroll bar's thumb is, as a part of its track.</summary>
    constexpr float SMALLEST_THUMB = 0.05f;

    SDL_Rect rectOf(Rml::Element& element)
    {
        const Rml::Vector2f at = element.GetAbsoluteOffset(Rml::BoxArea::Content);
        const Rml::Vector2f size = element.GetBox().GetSize(Rml::BoxArea::Content);
        return {static_cast<int>(std::lround(at.x)), static_cast<int>(std::lround(at.y)),
                static_cast<int>(std::lround(size.x)), static_cast<int>(std::lround(size.y))};
    }

    /// <summary>The texts of the menus' own words for a toolbar's button.</summary>
    std::string tipOf(uint32_t command)
    {
        std::string tip = uiText(commandName(command));

        if (const auto shortcut = shortcutOf(command); shortcut.has_value())
        {
            tip += std::format(" ({})", uiText(std::string_view(shortcutText(*shortcut))));
        }

        return tip;
    }

    std::optional<Pane> paneOf(uint32_t command)
    {
        const auto* pane = std::ranges::find(PANES, command, &Pane::command);
        return pane != std::end(PANES) ? std::optional(*pane) : std::nullopt;
    }

    /// <summary>
    /// Whether <paramref name="command"/> can be used while a value is picked on the map for a box: the map's own, of which
    /// another tool ends the pick, and what only shows something.
    /// </summary>
    bool isForPicking(uint32_t command)
    {
        constexpr uint32_t SHOWING_COMMANDS[] = {ID_EDIT_SEARCH_FEATURES, ID_HELP, ID_VIEW_DARK_THEME};
        return MapPanel::hasCommand(command) || paneOf(command).has_value() ||
               std::ranges::contains(SHOWING_COMMANDS, command);
    }

    /// <summary>The first element under <paramref name="element"/> that <paramref name="isIt"/>; null for none.</summary>
    Rml::Element* findUnder(Rml::Element& element, const std::function<bool(const Rml::Element&)>& isIt)
    {
        for (int i = 0; i < element.GetNumChildren(); i++)
        {
            Rml::Element& child = *element.GetChild(i);

            if (!child.IsVisible())
            {
                continue;
            }

            if (isIt(child))
            {
                return &child;
            }

            if (Rml::Element* found = findUnder(child, isIt); found != nullptr)
            {
                return found;
            }
        }

        return nullptr;
    }
}

void MainWindow::measure()
{
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(_window.get(), &width, &height);
    const float shown = SDL_GetWindowDisplayScale(_window.get());
    // A system that can't tell says 0.
    _ui->setSize(width, height, _options.scale.value_or(shown > 0.0f ? shown : 1.0f));
}

void MainWindow::useTheme()
{
    const std::optional<bool> isChosen = _options.isDark.has_value() ? _options.isDark : _settings.isDark;
    _ui->setDark(isChosen.value_or(SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK));
}

void MainWindow::layOut()
{
    const auto pixelScale = static_cast<int32_t>((std::max)(1.0f, std::floor(_ui->scale())));
    _map->setPlace(rectOf(part("map-view")), pixelScale);
    _tactical->setPlace(rectOf(part("tactical-view")), _ui->scale());
    _scrollBars[0].track = &part("scroll-across");
    _scrollBars[0].thumb = &part("thumb-across");
    _scrollBars[1].track = &part("scroll-down");
    _scrollBars[1].thumb = &part("thumb-down");
}

void MainWindow::update()
{
    // Laid out first, as the lists make what's in view, and then with what they made.
    _ui->update();

    if (_panes->update())
    {
        _ui->update();
    }

    layOut();
    _library->update();
    _find->update();
    updateProblems();
    _problems->update();

    if (isBoxShown())
    {
        _boxes.back().box.get().update();
    }

    updateToolbars();
    updateTitle();
    updateScrollBars();
    updateStatus();
    updateTip();
    _ui->update();
}

void MainWindow::draw()
{
    const COLORREF ground = (_ui->isDark() ? DARK_COLORS : LIGHT_COLORS).pane;
    bool isDrawn = SDL_SetRenderDrawColor(_renderer.get(), GetRValue(ground), GetGValue(ground), GetBValue(ground),
                                          SDL_ALPHA_OPAQUE) &&
                   SDL_RenderClear(_renderer.get());

    if (!isDrawn)
    {
        fail(std::format("The window can't be cleared: {}", SDL_GetError()));
        return;
    }

    if (auto drawn = _map->draw(); !drawn)
    {
        fail(drawn.error());
    }

    if (_document.map != nullptr && !part("tactical").IsClassSet(HIDDEN))
    {
        if (auto drawn = _tactical->draw(*_document.map); !drawn)
        {
            fail(drawn.error());
        }
    }

    // The documents leave the two maps' places open.
    if (auto drawn = _ui->draw(); !drawn)
    {
        fail(std::format("The window's text can't be drawn: {}", drawn.error()));
    }
}

std::expected<void, std::string> MainWindow::writePicture(const std::filesystem::path& file)
{
    update();
    draw();
    const MCSdlHandle<SDL_Surface> surface(SDL_RenderReadPixels(_renderer.get(), nullptr));

    if (surface == nullptr || !SDL_SavePNG(surface.get(), file.string().c_str()))
    {
        return std::unexpected(std::format("The picture {} can't be written: {}", file.string(), SDL_GetError()));
    }

    return {};
}

void MainWindow::showMenus()
{
    _menus = menuBarOf(_isMatch, hasCommand);
    const std::filesystem::path here = filePath(EditorDataPath() + MAPS_FOLDER);
    std::vector<std::string> names;
    _recentHere.clear();

    for (const std::filesystem::path& map : _settings.recentMaps)
    {
        // The maps of a copy of the game are only that copy's.
        if (std::error_code error; std::filesystem::equivalent(map.parent_path(), here, error))
        {
            _recentHere.push_back(map);
            names.push_back(map.stem().string());
        }
    }

    addRecentMaps(_menus, names);

    if (_menuBar != nullptr)
    {
        _menuBar->show(_menus);
    }
}

MenuItemState MainWindow::stateOf(uint32_t command)
{
    const bool hasMap = _document.map != nullptr;

    if (isBoxShown())
    {
        // Quit at the start's boxes loses nothing.
        return {.isEnabled = command == ID_APP_EXIT && !hasMap};
    }

    if (isFieldCommand(command))
    {
        return {};
    }

    // A field here takes nothing back, and the map's last change isn't what is meant: Windows' fields keep these too.
    if (_ui->isTyping() && (command == ID_UNDO || command == ID_REDO))
    {
        return {.isEnabled = false};
    }

    // The box that waits for a pick comes back to the map it knows, and no other box opens over it.
    if (_isPicking && !isForPicking(command))
    {
        return {.isEnabled = false};
    }

    if (const auto pane = paneOf(command); pane.has_value())
    {
        return {.isChecked = !part(pane->id).IsClassSet(HIDDEN)};
    }

    if (command - ID_FILE_MRU_FIRST < _recentHere.size())
    {
        return {};
    }

    if (isMissionBox(command))
    {
        return {.isEnabled = hasMap};
    }

    switch (command)
    {
        case ID_FILE_NEW:
        case ID_FILE_OPEN:
        case ID_APP_ABOUT:
        case ID_APP_EXIT:
        case ID_EDIT_SEARCH_FEATURES:
        case ID_HELP:
            return {};
        case ID_VIEW_DARK_THEME:
            return {.isChecked = _ui->isDark()};
        case ID_FILE_SAVE:
        case ID_FILE_SAVE_AS:
        case ID_FILE_SAVE_MAP_ONLY:
        case ID_MISSION_OBJECTIVES_TEAM_1:
        case ID_MISSION_OBJECTIVES_TEAM_2:
        case ID_FILE_WRITE_DISTRIBUTION_FILE_DPK:
        case ID_EDIT_FIND:
            return {.isEnabled = hasMap};
        case ID_MISSION_PREVIEW:
            return {.isEnabled = hasMap && _isMatch};
        case ID_MISSION_EVENTS:
            return {.isEnabled = _map->canEditObjects()};
        default:
            break;
    }

    const CommandState state = _map->stateOfCommand(command);
    std::string text = MCWindows1252::Utf8Of(state.text.GetString());
    // Windows' text of an item has its shortcut after a tab, and its letter's mark.
    text.erase((std::min)(text.find('\t'), text.size()));
    std::erase(text, '&');
    return {.isEnabled = state.isEnabled, .isChecked = state.isChecked, .text = std::move(text)};
}

void MainWindow::showToolbars()
{
    const auto show = [this](const char* id, std::span<const uint32_t> commands)
    {
        std::string rml;
        bool isLineDue = false;

        for (const uint32_t command : commands)
        {
            if (command == 0)
            {
                isLineDue = !rml.empty();
                continue;
            }

            // A command to come has no button yet.
            if (!hasCommand(command))
            {
                continue;
            }

            rml += std::exchange(isLineDue, false) ? "<div class=\"group\"></div>" : "";
            rml += std::format("<button class=\"tool\" id=\"tool-{}\" act=\"command\" value=\"{}\" title=\"{}\"><img "
                               "src=\"icon:{}\"/></button>",
                               command, command, tipOf(command), command);
            _toolbarCommands.push_back(command);
        }

        part(id).SetInnerRML(rml);
    };

    show("standard-bar", STANDARD_COMMANDS);
    show("main-bar", TOOL_COMMANDS);
}

void MainWindow::updateToolbars()
{
    if (isBoxShown())
    {
        return;
    }

    for (const uint32_t command : _toolbarCommands)
    {
        const MenuItemState state = stateOf(command);
        Rml::Element& button = part(std::format("tool-{}", command).c_str());
        button.SetClass("on", state.isChecked && state.isEnabled);
        button.SetClass("off", !state.isEnabled);
    }
}

void MainWindow::updateTitle()
{
    const CString program = resourceText(AFX_IDS_APP_TITLE);
    const CString title = _document.map != nullptr ? _document.shownName() + " - " + program : program;

    if (std::string shown = MCWindows1252::Utf8Of(title.GetString()); shown != _title)
    {
        _title = std::move(shown);
        SDL_SetWindowTitle(_window.get(), _title.c_str());
    }
}

void MainWindow::updateScrollBars()
{
    const bool hasMap = _document.map != nullptr;

    for (const ScrollBar& scrollBar : _scrollBars)
    {
        scrollBar.track->SetClass(HIDDEN, !hasMap);

        if (!hasMap)
        {
            continue;
        }

        const MapPanel::Bar bar = _map->bar(scrollBar.isAcross);
        const float length = std::clamp(bar.length, SMALLEST_THUMB, 1.0f);
        const float start = bar.length < 1.0f ? bar.start / (1.0f - bar.length) * (1.0f - length) : 0.0f;
        constexpr float PERCENT = 100.0f;
        scrollBar.thumb->SetProperty(scrollBar.isAcross ? "left" : "top", std::format("{:.3f}%", start * PERCENT));
        scrollBar.thumb->SetProperty(scrollBar.isAcross ? "width" : "height", std::format("{:.3f}%", length * PERCENT));
    }
}

void MainWindow::dragScrollBar()
{
    const ScrollBar& scrollBar = _scrollBars[*_heldBar];
    const SDL_Rect track = rectOf(*scrollBar.track);
    const auto start = static_cast<float>(scrollBar.isAcross ? track.x : track.y);
    const auto size = static_cast<float>(scrollBar.isAcross ? track.w : track.h);
    const float at = ((scrollBar.isAcross ? _pointer.x : _pointer.y) - _heldAt - start) / size;
    const MapPanel::Bar bar = _map->bar(scrollBar.isAcross);
    const float length = std::clamp(bar.length, SMALLEST_THUMB, 1.0f);

    if (length < 1.0f)
    {
        _map->moveBar(scrollBar.isAcross, std::clamp(at / (1.0f - length), 0.0f, 1.0f) * (1.0f - bar.length));
    }
}

void MainWindow::setIndicator(const char* id, const CString& text)
{
    Rml::Element& indicator = part(id);

    if (const std::string rml = uiText(text); rml != indicator.GetInnerRML())
    {
        indicator.SetInnerRML(rml);
    }
}

void MainWindow::showPlace(const PlaceTexts& place)
{
    setIndicator("place-cell", place.cell);
    setIndicator("place-x", place.x);
    setIndicator("place-y", place.y);
    setIndicator("place-z", place.z);
    setIndicator("place-block", place.block);
    setIndicator("place-vertex", place.vertex);
    setIndicator("place-range", place.range);
    setIndicator("place-area", place.area);
}

void MainWindow::showDelta(const CString& delta)
{
    setIndicator("place-delta", delta);
}

void MainWindow::showStatus(const CString& text)
{
    _status = MCWindows1252::Utf8Of(text.GetString());
    part("status-text").SetInnerRML(uiText(text));
}

void MainWindow::updateStatus()
{
    const bool hasMap = _document.map != nullptr;
    CString units;
    CString turrets;
    CString needs;

    if (const auto* match = dynamic_cast<MultiMap*>(_document.map); match != nullptr && _isMatch)
    {
        const MCMapStatus status = MCMapStatusOf(match->contents());
        units = status.Units.c_str();
        turrets = status.Turrets.c_str();
        needs = status.Needs.c_str();
    }

    setIndicator("map-setting", hasMap ? _map->settingText() : CString());
    setIndicator("map-units", units);
    setIndicator("map-turrets", turrets);
    setIndicator("map-needs", needs);
    part("place").SetClass(HIDDEN, !hasMap);
    part("library").SetClass(HIDDEN, !hasMap);
}

void MainWindow::updateProblems()
{
    // Not in the middle of a row of edits.
    if (_document.map == nullptr)
    {
        setIndicator("map-problems", CString());
        _problems->setProblems({}, CString());
        return;
    }

    if (_map->isDragging())
    {
        return;
    }

    const ProblemsState state = _document.problemsState();

    if (state != _problemsState)
    {
        _problemsState = state;
        _problemsAt = now() + PROBLEMS_DELAY;
    }

    if (_problemsAt != 0 && now() >= _problemsAt)
    {
        _problemsAt = 0;
        MapProblems problems = _document.findProblems();
        setIndicator("map-problems", MCProblemCount(problems.list.size()).c_str());
        _problems->setProblems(std::move(problems.list),
                               resourceText(problems.hasMission ? IDS_NO_PROBLEMS : IDS_NO_MISSION));
    }
}

void MainWindow::togglePane(uint32_t command)
{
    Rml::Element& pane = part(paneOf(command)->id);
    pane.SetClass(HIDDEN, !pane.IsClassSet(HIDDEN));
    keepSettings();
}

void MainWindow::closePane(std::string_view id)
{
    const auto* pane = std::ranges::find(PANES, id, &Pane::id);

    if (pane != std::end(PANES) && stateOf(pane->command).isChecked)
    {
        togglePane(pane->command);
    }
}

void MainWindow::restorePanes()
{
    for (const Pane& pane : PANES)
    {
        if (const auto kept = _settings.panes.find(pane.id); kept != _settings.panes.end())
        {
            part(pane.id).SetClass(HIDDEN, !kept->second);
        }
    }

    _panes = std::make_unique<PaneFrame>(*_main, _settings.layout);
}

void MainWindow::keepSettings()
{
    if (_options.settings.empty())
    {
        return;
    }

    for (const Pane& pane : PANES)
    {
        _settings.panes.insert_or_assign(pane.id, !part(pane.id).IsClassSet(HIDDEN));
    }

    _settings.layout = _panes->layout();

    const SDL_WindowFlags flags = SDL_GetWindowFlags(_window.get());
    _settings.isMaximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;

    if ((flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) == 0)
    {
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(_window.get(), &width, &height);
        const float scale = _options.scale.value_or(1.0f);
        const auto points = [scale](int size) { return static_cast<int32_t>(static_cast<float>(size) / scale); };
        _settings.size = EditorSettings::Size{points(width), points(height)};
    }

    if (_settings == _settingsKept)
    {
        return;
    }

    if (const auto written = _settings.write(_options.settings); !written)
    {
        // Nothing of a map is lost with them.
        SDL_Log("%s", written.error().c_str());
        return;
    }

    _settingsKept = _settings;
}

void MainWindow::openPopup(const PopupMenu& popup, SDL_FPoint point)
{
    std::string rml;
    const auto has = [&](uint32_t command)
    { return hasCommand(command) && !std::ranges::contains(popup.removed, command); };

    for (const MenuEntry& entry : popupMenuOf(popup.menu, has))
    {
        if (entry.kind == MenuEntry::Kind::Separator)
        {
            rml += "<div class=\"rule\"></div>";
            continue;
        }

        const bool isAsked = std::ranges::contains(MapView::POPUP_EDIT_COMMANDS, entry.command);
        const bool isEnabled = isAsked ? _map->popupHas(entry.command) : stateOf(entry.command).isEnabled;
        const bool isChecked = entry.command == popup.checked;
        const auto shortcut = shortcutOf(entry.command);
        rml += std::format("<button class=\"item{}{}\" act=\"popup\" value=\"{}\"><div class=\"tick\">{}</div><div "
                           "class=\"text\">{}</div><div class=\"keys\">{}</div></button>",
                           isEnabled ? "" : " off", isChecked ? " on" : "", entry.command,
                           isChecked ? std::format("<img src=\"sign:{}\"/>", static_cast<int>(EditorIcon::Check)) : "",
                           uiText(std::string_view(entry.text)),
                           shortcut.has_value() ? uiText(std::string_view(shortcutText(*shortcut))) : "");
    }

    if (rml.empty())
    {
        return;
    }

    Rml::Element& menu = part("popup");
    menu.SetInnerRML(rml);
    menu.SetClass(HIDDEN, false);
    _isPopupOpen = true;
    _ui->update();
    // Beside the pointer, or on its other side where there's no room.
    const Rml::Vector2f size = menu.GetBox().GetSize(Rml::BoxArea::Border);
    const Rml::Vector2i window = _ui->context().GetDimensions();
    const auto place = [](float at, float length, int room)
    { return at + length <= static_cast<float>(room) ? at : (std::max)(0.0f, at - length); };
    menu.SetProperty("left", std::format("{}px", place(point.x, size.x, window.x)));
    menu.SetProperty("top", std::format("{}px", place(point.y, size.y, window.y)));
}

void MainWindow::closePopup()
{
    if (_isPopupOpen)
    {
        _isPopupOpen = false;
        part("popup").SetClass(HIDDEN, true);
    }
}

void MainWindow::addTip(Rml::ElementDocument& document)
{
    Rml::ElementPtr tip = document.CreateElement("div");
    tip->SetId(TIP);
    tip->SetClass(HIDDEN, true);
    document.AppendChild(std::move(tip));
}

void MainWindow::hideTip()
{
    _tip.clear();
    find(TIP)->SetClass(HIDDEN, true);
}

void MainWindow::updateTip()
{
    std::string tip;

    for (Rml::Element* element = _ui->context().GetHoverElement(); element != nullptr && tip.empty();
         element = element->GetParentNode())
    {
        tip = element->GetAttribute<Rml::String>("title", "");

        if (element->HasAttribute(SHOWN_WHOLE) && element->GetScrollWidth() > element->GetClientWidth())
        {
            tip = element->GetInnerRML();
        }
    }

    Rml::Element& shown = *find(TIP);
    const uint64_t time = now();

    if (tip != _tip)
    {
        _tip = tip;
        _tipAt = time + TIP_DELAY;
        shown.SetClass(HIDDEN, true);
    }
    else if (!tip.empty() && time >= _tipAt && shown.IsClassSet(HIDDEN))
    {
        shown.SetInnerRML(tip);
        shown.SetClass(HIDDEN, false);
        _ui->update();
        const float width = shown.GetBox().GetSize(Rml::BoxArea::Border).x;
        const auto room = static_cast<float>(_ui->context().GetDimensions().x);
        shown.SetProperty("left", std::format("{}px", (std::max)(0.0f, (std::min)(_pointer.x, room - width))));
        shown.SetProperty("top", std::format("{}px", _pointer.y + TIP_DISTANCE * _ui->scale()));
    }
}

int MainWindow::showSystemMessage(const EditorMessage& message)
{
    const UINT buttons = message.style & MB_TYPEMASK;
    std::vector<SDL_MessageBoxButtonData> shown;
    const auto add = [&shown](int id, const char* text, SDL_MessageBoxButtonFlags flags)
    { shown.push_back({.flags = flags, .buttonID = id, .text = text}); };
    constexpr SDL_MessageBoxButtonFlags ENTER = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    constexpr SDL_MessageBoxButtonFlags ESCAPE = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;

    if (buttons == MB_YESNO || buttons == MB_YESNOCANCEL)
    {
        add(IDYES, "Yes", ENTER);
        add(IDNO, "No", buttons == MB_YESNO ? ESCAPE : 0);
    }
    else
    {
        add(IDOK, "OK", buttons == MB_OK ? ENTER | ESCAPE : ENTER);
    }

    if (buttons == MB_YESNOCANCEL || buttons == MB_OKCANCEL)
    {
        add(IDCANCEL, "Cancel", ESCAPE);
    }

    const UINT icon = message.style & MB_ICONMASK;
    const std::string title = MCWindows1252::Utf8Of(message.caption.GetString());
    std::string text = MCWindows1252::Utf8Of(message.text.GetString());
    // The editor's code writes a file's path as Windows does: here it's as the system shows it.
    std::ranges::replace(text, '\\', static_cast<char>(std::filesystem::path::preferred_separator));
    const SDL_MessageBoxData data = {
        .flags = icon == MB_ICONERROR     ? SDL_MESSAGEBOX_ERROR
                 : icon == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING
                                          : SDL_MESSAGEBOX_INFORMATION,
        .window = _window.get(),
        .title = title.c_str(),
        .message = text.c_str(),
        .numbuttons = static_cast<int>(shown.size()),
        .buttons = shown.data(),
    };

    int answer = 0;

    if (!SDL_ShowMessageBox(&data, &answer) || answer <= 0)
    {
        // Not shown, or closed without a button: what loses nothing, and to a question of yes or no neither.
        SDL_Log("A message of the map editor wasn't answered (%s): %s", SDL_GetError(), text.c_str());
        return buttons == MB_YESNO ? 0 : shown.back().buttonID;
    }

    return answer;
}

std::optional<WindowUi::Picture> MainWindow::picture(std::string_view name) const
{
    if (!_boxes.empty())
    {
        if (std::optional<WindowUi::Picture> found = _boxes.back().box.get().picture(name); found.has_value())
        {
            return found;
        }
    }

    return _library != nullptr ? _library->picture(name) : std::nullopt;
}

Rml::Element* MainWindow::find(const std::string& id)
{
    Rml::ElementDocument& document = isBoxShown() ? _boxes.back().document.get() : *_main;
    return document.GetElementById(id);
}

Rml::Element* MainWindow::findButton(const std::string& text)
{
    Rml::ElementDocument& document = isBoxShown() ? _boxes.back().document.get() : *_main;
    const std::string shown = uiText(std::string_view(text));
    return findUnder(document, [&](const Rml::Element& element)
                     { return element.GetTagName() == "button" && element.GetInnerRML().contains(shown); });
}
