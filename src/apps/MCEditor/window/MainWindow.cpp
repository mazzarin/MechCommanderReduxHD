#include "stdafx.h"
#include "window/MainWindow.h"
#include "DistributionWrite.h"
#include "EditorFiles.h"
#include "EditorGuide.h"
#include "EditorPath.h"
#include "EditorText.h"
#include "MissionRecovery.h"
#include "resource.h"
#include "ui/MCRmlInput.h"
#include "window/BuildingBoxes.h"
#include "window/CampaignBox.h"
#include "window/DropZoneBoxes.h"
#include "window/EventBoxes.h"
#include "window/HeightBox.h"
#include "window/MapBoxes.h"
#include "window/MissionBoxes.h"
#include "window/ObjectiveBoxes.h"
#include "window/StartBoxes.h"
#include "window/UnitBoxes.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>

#include <format>
#include <utility>

// The window's life: its start, its events, its commands and its boxes. Its parts are in MainWindowParts.cpp.

namespace
{
    constexpr char MAIN_DOCUMENT[] = "editor.rml";
    /// <summary>The window's size the first time, in points.</summary>
    constexpr EditorSettings::Size FIRST_SIZE = {1440, 900};
    /// <summary>The game, as a message that it doesn't start calls it.</summary>
    constexpr char GAME_NAME[] = "MechCommander Redux HD";
    /// <summary>How often the open map's files are looked at, in milliseconds.</summary>
    constexpr uint64_t FILES_INTERVAL = 600;
    constexpr int VSYNC = 1;
    /// <summary>How long the window waits for something to happen, in milliseconds: as it scrolls, and with nothing on.</summary>
    constexpr int32_t MOVING_WAIT = 15;
    constexpr int32_t IDLE_WAIT = 250;
    /// <summary>How far a step of the wheel scrolls the map, in points.</summary>
    constexpr float WHEEL_STEP = 24.0f;
    /// <summary>
    /// How far a pinch goes for a step of the zoom, each twice the last: more than half way, so that fingers held there
    /// don't go in and out.
    /// </summary>
    constexpr float PINCH_STEP = 1.5f;
    constexpr float ZOOM_STEP = 2.0f;
    constexpr int MILLISECONDS = 1000;
    /// <summary>How many clicks one after another SDL counts for a double click.</summary>
    constexpr uint8_t DOUBLE_CLICK = 2;
    constexpr char TACTICAL_PANE[] = "tactical";

    // The documents' acts that are the window's (the boxes' and the library's are theirs).
    constexpr std::string_view COMMAND_ACT = "command";
    constexpr std::string_view POPUP_ACT = "popup";
    constexpr std::string_view CLOSE_PANE_ACT = "close-pane";
    constexpr std::string_view PROBLEMS_ACT = "map-problems";
    constexpr std::string_view ACCEPT_ACT = "ok";
    constexpr std::string_view CANCEL_ACT = "cancel";

    /// <summary>Whether the key of the system's shortcuts is held: Command on the Mac, Control elsewhere.</summary>
    bool isCommandHeld(SDL_Keymod held)
    {
#ifdef __APPLE__
        return (held & SDL_KMOD_GUI) != 0;
#else
        return (held & SDL_KMOD_CTRL) != 0;
#endif
    }

    /// <summary>The key a text field does <paramref name="command"/> with; none for another command.</summary>
    std::optional<Rml::Input::KeyIdentifier> fieldKeyOf(uint32_t command)
    {
        switch (command)
        {
            case ID_EDIT_CUT:
                return Rml::Input::KI_X;
            case ID_EDIT_COPY:
                return Rml::Input::KI_C;
            case ID_EDIT_PASTE:
                return Rml::Input::KI_V;
            case ID_SELECT_ALL:
                return Rml::Input::KI_A;
            default:
                return std::nullopt;
        }
    }

    std::unexpected<std::string> sdlFailed(std::string_view what)
    {
        return std::unexpected(std::format("{}: {}", what, SDL_GetError()));
    }
}

MainWindow::MainWindow(Options options) : _options(std::move(options)), _document(*this), _pieces(*this)
{
    _scrollBars[0].isAcross = true;
}

MainWindow::~MainWindow()
{
    showEditorMessagesBy({});
    _menuBar.reset();
    _library.reset();
}

std::expected<std::unique_ptr<MainWindow>, std::string> MainWindow::make(Options options)
{
    std::unique_ptr<MainWindow> made(new MainWindow(std::move(options)));

    if (!made->_options.settings.empty())
    {
        made->_settings = EditorSettings::read(made->_options.settings);
        made->_settingsKept = made->_settings;
    }

    if (auto started = made->start(); !started)
    {
        return std::unexpected(started.error());
    }

    return made;
}

std::expected<void, std::string> MainWindow::start()
{
    if (auto opened = openWindow(); !opened)
    {
        return opened;
    }

    if (auto opened = openDocuments(); !opened)
    {
        return opened;
    }

    showEditorMessagesBy([this](const EditorMessage& message)
                         { return _options.showMessage ? _options.showMessage(message) : showSystemMessage(message); });

    if (_options.makeMenuBar)
    {
        // The menu's own loop is running as a command is chosen: it's done once that has ended.
        _menuBar = _options.makeMenuBar([this](uint32_t command) { return stateOf(command); },
                                        [this](uint32_t command)
                                        {
                                            _chosen.push_back(command);
                                            SDL_Event event{};
                                            event.type = SDL_EVENT_USER;
                                            SDL_PushEvent(&event);
                                        });
    }

    showMenus();
    return {};
}

std::expected<void, std::string> MainWindow::openWindow()
{
    // Where the scale is given the window's points are pixels.
    const float scale = _options.scale.value_or(1.0f);
    const auto size = [scale](int32_t points) { return static_cast<int>(static_cast<float>(points) * scale); };
    EditorSettings::Size points = _options.size.value_or(_settings.size.value_or(FIRST_SIZE));

    // The screen may be another than the last time's.
    if (SDL_Rect screen{}; !_options.isHidden && SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &screen))
    {
        points = {(std::min)(points.width, screen.w), (std::min)(points.height, screen.h)};
    }

    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE |
                                  (_options.scale.has_value() ? 0 : SDL_WINDOW_HIGH_PIXEL_DENSITY) |
                                  (_options.isHidden       ? SDL_WINDOW_HIDDEN
                                   : _settings.isMaximized ? SDL_WINDOW_MAXIMIZED
                                                           : 0);
    _window.reset(SDL_CreateWindow(static_cast<LPCTSTR>(resourceText(AFX_IDS_APP_TITLE)), size(points.width),
                                   size(points.height), flags));

    if (_window == nullptr)
    {
        return sdlFailed("The editor's window can't be opened");
    }

    _renderer.reset(SDL_CreateRenderer(_window.get(), nullptr));

    if (_renderer == nullptr)
    {
        return sdlFailed("The editor's window can't be drawn in");
    }

    if (_options.isHidden)
    {
        // Drawn in a picture of its own: a hidden window's isn't there to read back.
        int width = 0;
        int height = 0;
        SDL_GetWindowSizeInPixels(_window.get(), &width, &height);
        _hiddenPicture.reset(
            SDL_CreateTexture(_renderer.get(), SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height));

        if (_hiddenPicture == nullptr || !SDL_SetRenderTarget(_renderer.get(), _hiddenPicture.get()))
        {
            return sdlFailed("The editor's window can't be drawn unseen");
        }
    }
    else if (!SDL_SetRenderVSync(_renderer.get(), VSYNC))
    {
        SDL_Log("The map editor draws without waiting for the screen: %s", SDL_GetError());
    }

    return {};
}

std::expected<void, std::string> MainWindow::openDocuments()
{
    auto ui = WindowUi::make(*_window, *_renderer, [this](std::string_view name) { return picture(name); });

    if (!ui)
    {
        return std::unexpected(ui.error());
    }

    _ui = std::move(*ui);
    measure();
    useTheme();
    auto main = _ui->load(MAIN_DOCUMENT);

    if (!main)
    {
        return std::unexpected(main.error());
    }

    _main = &main->get();
    _listener.listenTo(*_main);
    _map = std::make_unique<MapPanel>(*_renderer, static_cast<MapPanelOwner&>(*this));
    _tactical = std::make_unique<TacticalPanel>(*_renderer);
    _library = std::make_unique<LibraryPanel>(_pieces, *_main);
    _find = std::make_unique<FindPanel>(*_main);
    _problems = std::make_unique<ProblemsPanel>(*_main, [this](const MCMapPiece& piece) { _map->showPiece(piece); });
    showToolbars();
    restorePanes();
    showStatus(CString());
    _main->Show();
    return {};
}

std::expected<void, std::string> MainWindow::run()
{
    _recoveryAt = now() + RECOVERY_INTERVAL;

    if (!_options.isHidden)
    {
        // The window shows behind the first question.
        round();

        // One closed meanwhile asks nothing: a mission recovered now would go with it, and its copy.
        if (!_isClosed && !_failure.has_value())
        {
            attempt([this] { startUp(); });
        }
    }

    while (!_isClosed && !_failure.has_value())
    {
        round();
    }

    keepSettings();

    if (_failure.has_value())
    {
        // Nobody was asked about the map's changes: the next start does.
        attempt(
            [this]
            {
                if (_document.changedSinceRecoveryCopy())
                {
                    _document.keepRecoveryCopy();
                }
            });
        _document.leaveRecoveryCopies();
        return std::unexpected(*_failure);
    }

    return {};
}

void MainWindow::fail(const std::string& what)
{
    if (!_failure.has_value())
    {
        _failure = what;
    }
}

int32_t MainWindow::waitTime() const
{
    if (_options.whenIdle)
    {
        return 0;
    }

    if (_map->keepsMoving())
    {
        return MOVING_WAIT;
    }

    const double next = _ui->context().GetNextUpdateDelay() * MILLISECONDS;
    return static_cast<int32_t>(std::clamp(next, static_cast<double>(MOVING_WAIT), static_cast<double>(IDLE_WAIT)));
}

void MainWindow::attempt(const std::function<void()>& work)
{
    // One that nothing took ends what was being done, not the program and the map's changes with it, as MFC has it.
    try
    {
        work();
    }
    catch (CException* exception)
    {
        constexpr UINT TEXT_SIZE = 512;
        char text[TEXT_SIZE] = {};
        exception->GetErrorMessage(text, TEXT_SIZE);
        exception->Delete();
        showMessageBox(text, resourceText(IDS_MCEDITOR), MB_OK | MB_ICONWARNING);
    }
    catch (const std::exception& exception)
    {
        showMessageBox(exception.what(), resourceText(IDS_MCEDITOR), MB_OK | MB_ICONWARNING);
    }
}

void MainWindow::round()
{
    attempt([this] { takeEvents(); });

    if (_isClosed)
    {
        return;
    }

    attempt(
        [this]
        {
            _document.tick();
            keepRecoveryCopy();
            checkFiles();

            if (part(TACTICAL_PANE).IsVisible())
            {
                _tactical->tick(_document, now(),
                                _map->isDragging() || _isTacticalHeld || _heldBar.has_value() || _panes->isHeld());
            }
        });
    update();
    draw();
    // By what the map has just drawn.
    showOnePointer();

    if (!(_options.isHidden ? SDL_FlushRenderer(_renderer.get()) : SDL_RenderPresent(_renderer.get())))
    {
        fail(std::format("The window can't be shown: {}", SDL_GetError()));
    }

    // A box or a pick that's done goes first.
    if (_options.whenIdle && !_isClosed && !_failure.has_value() && !isWaitOver())
    {
        _options.whenIdle();
    }
}

bool MainWindow::isWaitOver() const
{
    return _isPickDone || (isBoxShown() && _boxes.back().box.get().isDone());
}

void MainWindow::takeEvents()
{
    SDL_Event event;

    if (SDL_WaitEventTimeout(&event, waitTime()))
    {
        do
        {
            // Of many movements the last is enough, but for a stroke: its tool works on what the pointer went over.
            if (event.type == SDL_EVENT_MOUSE_MOTION)
            {
                _pointer = {event.motion.x * density(), event.motion.y * density()};
                _isPointerMoved = true;

                if (_map->needsEveryMove())
                {
                    takeMotion();
                }

                continue;
            }

            takeMotion();
            take(event);
            takeActs();

            // What's left is for what comes after the box or the pick, as in Windows' boxes.
            if (isWaitOver())
            {
                return;
            }
        } while (SDL_PollEvent(&event));
    }

    takeMotion();
    takeActs();

    if (isWaitOver())
    {
        return;
    }

    for (const uint32_t command : std::exchange(_chosen, {}))
    {
        // The system's menu bar can be used over a menu of the map, whose object the command may take away.
        closePopup();
        doCommand(command);
    }

    if (_isClosing)
    {
        _isClosing = false;

        // As with MFC a box is answered first, but for one without a map or anything else to lose.
        if ((_document.map != nullptr && !_boxes.empty()) ||
            std::ranges::any_of(_boxes, [](const OpenedBox& opened) { return opened.box.get().keepsWindow(); }))
        {
            return;
        }

        _map->finishStroke();

        if (_document.mayGo())
        {
            _document.finishPictures();
            _isClosed = true;
        }
    }
}

void MainWindow::take(const SDL_Event& event)
{
    switch (event.type)
    {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            close();
            break;
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            measure();
            break;
        case SDL_EVENT_SYSTEM_THEME_CHANGED:
            useTheme();
            break;
        case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        {
            _ui->context().ProcessMouseLeave();
            _map->pointerLeft();
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            takePress(event.button);
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            takeRelease(event.button);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            takeWheel(event.wheel);
            break;
        case SDL_EVENT_PINCH_BEGIN:
            _pinch = 1.0f;
            break;
        case SDL_EVENT_PINCH_UPDATE:
            takePinch(event.pinch);
            break;
        case SDL_EVENT_KEY_DOWN:
            takeKey(event.key);
            break;
        case SDL_EVENT_KEY_UP:
        {
            if (const Rml::Input::KeyIdentifier key = MCRmlInput::KeyOf(event.key.key); key != Rml::Input::KI_UNKNOWN)
            {
                _ui->context().ProcessKeyUp(key, MCRmlInput::ModifiersOf(event.key.mod));
            }

            break;
        }
        case SDL_EVENT_TEXT_INPUT:
        {
            if (_ui->isTyping())
            {
                _ui->typeInField([&] { _ui->context().ProcessTextInput(event.text.text); });
            }

            break;
        }
        default:
            break;
    }
}

bool MainWindow::isOverMap() const
{
    const Rml::Element* hovered = _ui->context().GetHoverElement();
    return !isBoxShown() && hovered != nullptr && hovered == &part("map-view");
}

void MainWindow::takeMotion()
{
    if (!std::exchange(_isPointerMoved, false))
    {
        return;
    }

    _ui->context().ProcessMouseMove(static_cast<int>(_pointer.x), static_cast<int>(_pointer.y),
                                    MCRmlInput::ModifiersOf(SDL_GetModState()));

    _panes->showPointer(_ui->context().GetHoverElement());

    if (_panes->isHeld())
    {
        _panes->drag(_pointer);
    }
    else if (_heldBar.has_value())
    {
        dragScrollBar();
    }
    else if (_isTacticalHeld)
    {
        if (const std::optional<POINT> target = _tactical->targetAt(_pointer, true); target.has_value())
        {
            _map->centreOnTactical(*target);
        }
    }
    else if (_map->isDragging() || (isOverMap() && !_isPopupOpen))
    {
        _map->pointerMoved(_pointer, SDL_GetModState());
    }
    else
    {
        _map->pointerLeft();
    }
}

void MainWindow::takePress(const SDL_MouseButtonEvent& button)
{
    const Rml::Element* hovered = _ui->context().GetHoverElement();
    hideTip();

    if (_isPopupOpen && (hovered == nullptr || hovered->Closest("#popup") == nullptr))
    {
        closePopup();
        return;
    }

    // As on Windows, a press on what is off in a box leaves the keys with the field that has them.
    if (isBoxShown() && _ui->isTyping() && isOff(hovered))
    {
        return;
    }

    if (const int number = MCRmlInput::ButtonOf(button.button); number >= 0)
    {
        _ui->context().ProcessMouseButtonDown(number, MCRmlInput::ModifiersOf(SDL_GetModState()));
    }

    if (button.button != SDL_BUTTON_LEFT || isBoxShown())
    {
        return;
    }

    if (isOverMap())
    {
        const bool isDouble = button.clicks == DOUBLE_CLICK;

        // While something is picked on the map for a box, a double click picks once, and opens no other box.
        if (isDouble && _isPicking)
        {
            return;
        }

        // The building under the pointer, or the unit there or beside it.
        if (const UINT settings = isDouble ? _map->settingsAt(_pointer) : 0; settings != 0)
        {
            doCommand(settings);
            return;
        }

        if (MoverObject* const unit = isDouble ? _map->unitAt(_pointer) : nullptr; unit != nullptr)
        {
            showUnitSettings(*unit);
            return;
        }

        _map->pressed(_pointer, SDL_GetModState());
        return;
    }

    if (_panes->press(hovered, _pointer))
    {
        SDL_CaptureMouse(true);
        return;
    }

    if (hovered == &part("tactical-view") && _document.map != nullptr)
    {
        if (const std::optional<POINT> target = _tactical->targetAt(_pointer, false); target.has_value())
        {
            _isTacticalHeld = SDL_CaptureMouse(true);
            _map->centreOnTactical(*target);
        }

        return;
    }

    for (size_t i = 0; i < _scrollBars.size(); i++)
    {
        const ScrollBar& bar = _scrollBars[i];

        if (hovered != nullptr && (hovered == bar.thumb || hovered == bar.track))
        {
            const Rml::Vector2f start = bar.thumb->GetAbsoluteOffset(Rml::BoxArea::Border);
            const Rml::Vector2f size = bar.thumb->GetBox().GetSize(Rml::BoxArea::Border);
            // Beside the thumb its middle comes to the pointer.
            _heldAt = hovered == bar.track ? (bar.isAcross ? size.x : size.y) / 2.0f
                                           : (bar.isAcross ? _pointer.x - start.x : _pointer.y - start.y);
            _heldBar = i;
            SDL_CaptureMouse(true);
            dragScrollBar();
        }
    }
}

void MainWindow::takeRelease(const SDL_MouseButtonEvent& button)
{
    if (const int number = MCRmlInput::ButtonOf(button.button); number >= 0)
    {
        _ui->context().ProcessMouseButtonUp(number, MCRmlInput::ModifiersOf(SDL_GetModState()));
    }

    if (button.button == SDL_BUTTON_LEFT)
    {
        if (_panes->isHeld())
        {
            SDL_CaptureMouse(false);
            _panes->release();
            keepSettings();
        }

        if (_heldBar.has_value() || _isTacticalHeld)
        {
            SDL_CaptureMouse(false);
            _heldBar.reset();
            _isTacticalHeld = false;
        }

        _map->released();
    }
    else if (button.button == SDL_BUTTON_RIGHT && isOverMap())
    {
        if (const std::optional<PopupMenu> popup = _map->menuAt(_pointer, _isMatch); popup.has_value())
        {
            openPopup(*popup, _pointer);
        }
    }
}

void MainWindow::takeWheel(const SDL_MouseWheelEvent& wheel)
{
    if (!isOverMap())
    {
        _ui->context().ProcessMouseWheel(Rml::Vector2f(-wheel.x, -wheel.y), MCRmlInput::ModifiersOf(SDL_GetModState()));
        return;
    }

    // The map follows the fingers on a trackpad. With the shortcuts' key held a step zooms.
    if (isCommandHeld(SDL_GetModState()))
    {
        _wheelZoom += wheel.y;

        if (std::abs(_wheelZoom) >= 1.0f)
        {
            zoomAtPointer(_wheelZoom > 0.0f);
            _wheelZoom = 0.0f;
        }

        return;
    }

    const float step = WHEEL_STEP * _ui->scale();
    _map->scrolled(wheel.x * step, -wheel.y * step);
}

void MainWindow::takePinch(const SDL_PinchFingerEvent& pinch)
{
    if (!isOverMap() || pinch.scale <= 0.0f)
    {
        return;
    }

    _pinch *= pinch.scale;

    // Past the last step it counts from there, or the fingers' first move back would zoom the other way.
    if (_pinch >= PINCH_STEP)
    {
        _pinch = zoomAtPointer(true) ? _pinch / ZOOM_STEP : 1.0f;
    }
    else if (_pinch <= 1.0f / PINCH_STEP)
    {
        _pinch = zoomAtPointer(false) ? _pinch * ZOOM_STEP : 1.0f;
    }
}

bool MainWindow::zoomAtPointer(bool zoomIn)
{
    // Not in the middle of a drag: a selection has where it began in the view's pixels.
    if (_map->isDragging() || !stateOf(zoomIn ? ID_VIEW_ZOOM_IN : ID_VIEW_ZOOM_OUT).isEnabled)
    {
        return false;
    }

    _map->zoomAt(_pointer, zoomIn);
    return true;
}

void MainWindow::showOnePointer()
{
    const bool isDrawn = _map->showsPointer() && (_map->isDragging() || (isOverMap() && !_isPopupOpen));

    if (isDrawn == SDL_CursorVisible() && !(isDrawn ? SDL_HideCursor() : SDL_ShowCursor()))
    {
        SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, "The map editor can't %s the system's pointer: %s",
                     isDrawn ? "hide" : "show", SDL_GetError());
    }
}

void MainWindow::giveKey(const SDL_KeyboardEvent& key)
{
    if (const Rml::Input::KeyIdentifier known = MCRmlInput::KeyOf(key.key); known != Rml::Input::KI_UNKNOWN)
    {
        _ui->context().ProcessKeyDown(known, MCRmlInput::TextBoxModifiers(known, MCRmlInput::ModifiersOf(key.mod)));
    }
}

bool MainWindow::takeListKey(const SDL_KeyboardEvent& key)
{
    // A click in one focuses the part of it clicked.
    Rml::ElementFormControlSelect* list = nullptr;

    for (Rml::Element* focus = _ui->context().GetFocusElement(); focus != nullptr && list == nullptr;
         focus = focus->GetParentNode())
    {
        list = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(focus);
    }

    if (list == nullptr)
    {
        return false;
    }

    switch (key.key)
    {
        case SDLK_UP:
        case SDLK_DOWN:
        {
            giveKey(key);
            return true;
        }
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_ESCAPE:
        {
            const bool isOpen = list->IsSelectBoxVisible();
            key.key == SDLK_ESCAPE ? list->CancelSelectBox() : list->HideSelectBox();
            return isOpen;
        }
        default:
            return false;
    }
}

void MainWindow::takeBoxKey(const SDL_KeyboardEvent& key)
{
    if (takeListKey(key))
    {
        return;
    }

    WindowBox& box = _boxes.back().box;
    Rml::Element* focus = _ui->context().GetFocusElement();
    const bool isOnButton = focus != nullptr && focus->GetTagName() == "button";

    if (key.key == SDLK_ESCAPE)
    {
        box.cancel();
    }
    else if (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER)
    {
        if (_ui->isTypingLines())
        {
            // RmlUi leaves a line's end to the letters typed.
            _ui->context().ProcessTextInput('\n');
        }
        else
        {
            // On a check box or a radio button, Enter is the box's own, as in Windows' boxes.
            isOnButton && focus->IsClassSet("push") ? focus->Click() : box.enter();
        }
    }
    else if (key.key == SDLK_SPACE && isOnButton)
    {
        focus->Click();
    }
    else if (!box.key(key.key))
    {
        // It may paste.
        _ui->typeInField([&] { giveKey(key); });

        // What's typed in the field that Tab went to replaces its text.
        if (Rml::Element* const next = _ui->context().GetFocusElement(); key.key == SDLK_TAB && next != nullptr)
        {
            pickTextOf(*next);
        }
    }
}

void MainWindow::takeKey(const SDL_KeyboardEvent& key)
{
    hideTip();

    if (_panes->isHeld() && key.key == SDLK_ESCAPE)
    {
        SDL_CaptureMouse(false);
        _panes->giveUp();
        return;
    }

    if (_isPopupOpen)
    {
        closePopup();

        if (key.key == SDLK_ESCAPE)
        {
            return;
        }
    }

    if (isBoxShown())
    {
        takeBoxKey(key);
        return;
    }

    if (_isPicking && (key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER))
    {
        _map->doCommand(ID_KEY_ENTER);
        return;
    }

    if (key.key == SDLK_F1)
    {
        showGuide();
        return;
    }

    const bool withCommand = isCommandHeld(key.mod);

    if (!withCommand &&
        ((_find->isFocused() && _find->key(key.key, (key.mod & SDL_KMOD_SHIFT) != 0)) ||
         (_library->isFocused() && _library->key(key.key)) || (_problems->isFocused() && _problems->key(key.key))))
    {
        return;
    }

    if (_ui->isTyping() && !withCommand)
    {
        giveKey(key);
        return;
    }

    if (takeListKey(key))
    {
        return;
    }

    // The character typed says "+" on every keyboard.
    const SDL_Keycode character = SDL_GetKeyFromScancode(key.scancode, key.mod, false);
    const std::optional<uint32_t> command =
        commandOfKey(key.key, character, withCommand, (key.mod & SDL_KMOD_SHIFT) != 0, (key.mod & SDL_KMOD_ALT) != 0);

    if (command.has_value() && hasCommand(*command))
    {
        doCommand(*command);
    }
    else
    {
        giveKey(key);
    }
}

void MainWindow::takeActs()
{
    for (const UiAct& act : _listener.take())
    {
        takeAct(act);

        if (isWaitOver())
        {
            return;
        }
    }
}

void MainWindow::takeAct(const UiAct& act)
{
    if (isBoxShown())
    {
        WindowBox& box = _boxes.back().box;

        if (act.name == ACCEPT_ACT && act.kind == Rml::EventId::Click)
        {
            box.accept();
        }
        else if (act.name == CANCEL_ACT && act.kind == Rml::EventId::Click)
        {
            box.cancel();
        }
        else
        {
            box.act(act);
        }

        return;
    }

    if (_library->act(act) || _find->act(act) || _problems->act(act) || act.kind != Rml::EventId::Click)
    {
        return;
    }

    if (act.name == PROBLEMS_ACT)
    {
        showProblems();
    }
    else if (act.name == POPUP_ACT)
    {
        closePopup();
        doCommand(wholeNumberOf<uint32_t>(act.value).value_or(0));
    }
    else if (act.name == COMMAND_ACT)
    {
        doCommand(wholeNumberOf<uint32_t>(act.value).value_or(0));
    }
    else if (act.name == CLOSE_PANE_ACT)
    {
        closePane(act.value);
    }
}

bool MainWindow::runBox(WindowBox& box)
{
    auto document = _ui->load(box.file());

    if (!document)
    {
        fail(document.error());
        return false;
    }

    closePopup();
    hideTip();
    _map->pointerLeft();
    _listener.listenTo(*document);
    addTip(*document);

    document->get().Show(Rml::ModalFlag::Modal, Rml::FocusFlag::None);

    _boxes.push_back({box, *document});
    const auto close = [this](Rml::ElementDocument* shown)
    {
        _boxes.pop_back();
        shown->Close();
        // What's left of its events goes with it.
        _listener.take();
    };

    // Closed whatever happens in it: the window waits for the boxes there are.
    const std::unique_ptr<Rml::ElementDocument, decltype(close)> shown(&document->get(), close);
    box.opened(*document);

    while (!box.isDone() && !_failure.has_value() && !_isClosed)
    {
        round();
    }

    return box.isAccepted() && !_failure.has_value();
}

std::optional<MapPick> MainWindow::pickOnMap(int32_t mode)
{
    /// <summary>What the pick came to, and whether its tool is still the tool.</summary>
    struct Answer
    {
        MapPick pick;
        bool isLeft = false;
    };

    class Asker final : public MapPickAsker
    {
    public:
        Asker(MainWindow& window, Answer& answer) : _window(window), _answer(answer) {}
        void showPrompt(const char* prompt) override { _window.showStatus(prompt); }

        void picked(const MapPick& pick) override
        {
            _answer.pick = pick;
            _window._isPickDone = true;
        }

        void left() override
        {
            _window._isPickDone = true;
            _answer.isLeft = true;
        }

    private:
        MainWindow& _window;
        Answer& _answer;
    };

    Answer answer;
    _isPickDone = false;

    if (!_map->startPicking(mode, std::make_unique<Asker>(*this, answer)))
    {
        return std::nullopt;
    }

    const auto showBoxes = [this](bool isShown)
    {
        _isPicking = !isShown;
        part("status").SetClass("picking", _isPicking);

        for (const OpenedBox& opened : _boxes)
        {
            isShown ? opened.document.get().Show(Rml::ModalFlag::Modal, Rml::FocusFlag::Keep)
                    : opened.document.get().Hide();
        }
    };

    hideTip();
    showBoxes(false);

    while (!_isPickDone && !_failure.has_value() && !_isClosed)
    {
        round();
    }

    // The tool goes before this does, as it tells the answer's place of its end.
    if (!answer.isLeft)
    {
        _map->endPicking();
    }

    closePopup();
    hideTip();
    _map->pointerLeft();
    _isPickDone = false;
    showBoxes(true);
    return answer.pick.isNothing() ? std::nullopt : std::optional(std::move(answer.pick));
}

void MainWindow::close()
{
    _isClosing = true;
}

void MainWindow::startUp()
{
    if (!_document.openRecovered() && !chooseEditor(true))
    {
        _isClosed = true;
    }
}

bool MainWindow::chooseEditor(bool isStart)
{
    for (;;)
    {
        ChooseEditorBox box;

        if (!runBox(box))
        {
            return false;
        }

        if (box.isCampaign() ? showCampaign() : isStart ? chooseMission(box.isMatch()) : makeNew(box.isMatch()))
        {
            return true;
        }
    }
}

bool MainWindow::chooseMission(bool isMatch)
{
    for (;;)
    {
        ChooseMissionBox box(isMatch);

        if (!runBox(box))
        {
            return false;
        }

        if (box.isNew() ? makeNew(isMatch) : open(isMatch, true))
        {
            return true;
        }
    }
}

bool MainWindow::makeNew(bool isMatch)
{
    NewMapBox box;
    return runBox(box) && _document.makeNew(isMatch, box.model().accept());
}

bool MainWindow::open(bool isMatch, bool isStart)
{
    do
    {
        OpenBox box(_document);

        if (!runBox(box))
        {
            return false;
        }

        if (_document.mayGo() && _document.openChosen(box.chosen(), box.withMission(), isMatch))
        {
            return true;
        }
    } while (isStart);

    return false;
}

void MainWindow::openRecent(size_t index)
{
    const std::filesystem::path file = _recentHere[index];

    if (_document.mayGo() && !_document.openNamed(file.stem().string().c_str()))
    {
        std::erase(_settings.recentMaps, file);
        keepSettings();
        showMenus();
    }
}

bool MainWindow::isBusy() const
{
    return !_boxes.empty() || _map->isDragging() || _map->isPicking() || _heldBar.has_value() || _isTacticalHeld ||
           _panes->isHeld();
}

void MainWindow::keepRecoveryCopy()
{
    if (now() < _recoveryAt)
    {
        return;
    }

    _recoveryAt = now() + (isBusy() ? RECOVERY_RETRY : RECOVERY_INTERVAL);

    if (!isBusy() && _document.changedSinceRecoveryCopy() && !_document.keepRecoveryCopy())
    {
        showStatus(resourceText(IDS_RECOVERY_NOT_KEPT));
    }
}

void MainWindow::checkFiles()
{
    if (now() < _filesAt || isBusy())
    {
        return;
    }

    _filesAt = now() + FILES_INTERVAL;

    if (_document.map == nullptr || !_document.changedOnDisk())
    {
        return;
    }

    CString message;

    if (_document.IsModified())
    {
        message.Format(IDS_FILES_CHANGED, static_cast<LPCTSTR>(_document.missionName()));

        if (AfxMessageBox(message, MB_YESNO | MB_ICONQUESTION) != IDYES)
        {
            _document.keepOverDisk();
            return;
        }
    }

    const POINT place = _map->scrollPosition();

    if (_document.takeFromDisk())
    {
        _map->scrollTo(place);
        message.Format(IDS_OPENED_AGAIN, static_cast<LPCTSTR>(_document.missionName()));
        showStatus(message);
    }
}

std::optional<std::filesystem::path> MainWindow::askFile(const SaveAsked& asked)
{
    if (_options.askFile)
    {
        return _options.askFile(asked);
    }

    SavePanel panel(*_window, asked);
    return runBox(panel) ? std::optional(panel.chosen()) : std::nullopt;
}

void MainWindow::writeDistributionFile()
{
    // Saved in full first, as Windows' editor does, so the files packed are the map's as it is now.
    if (!_document.save())
    {
        return;
    }

    const CString name = distributionNameOf(_document);

    if (name.IsEmpty())
    {
        AfxMessageBox(resourceText(IDS_THE_MISSION_MUST_BE), MB_OK | MB_ICONERROR);
        return;
    }

    DistributionBox box(
        name, distributionFolder(), [this](const SaveAsked& asked) { return askFile(asked); },
        [&](const std::filesystem::path& file, const MapPackAsked& asked)
        { return writeMapDistribution(_document, name, file, asked); }, true);

    if (runBox(box))
    {
        _settings.distributionFolder = box.written().parent_path();
        keepSettings();
        showStatusUtf8(std::format("Wrote {}.", box.written().filename().string()));
    }
}

std::filesystem::path MainWindow::distributionFolder() const
{
    // The system's box starts somewhere of the program's own without a folder.
    std::error_code error;
    const char* documents = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
    return std::filesystem::is_directory(_settings.distributionFolder, error)
               ? _settings.distributionFolder
               : std::filesystem::path(documents != nullptr ? documents : "");
}

bool MainWindow::showCampaign()
{
    const std::filesystem::path folder = distributionFolder();
    CampaignBox box(
        _document, _campaign, [this](WindowBox& asked) { return runBox(asked); },
        [this](const SaveAsked& asked) { return askFile(asked); }, folder);
    const bool opens = runBox(box);
    _campaign = box.name();

    if (box.folder() != folder)
    {
        _settings.distributionFolder = box.folder();
        keepSettings();
    }

    const std::optional<MapListing>& mission = box.toOpen();
    return opens && (!mission.has_value() || _document.openChosen(*mission, true, mission->match.value_or(false)));
}

void MainWindow::preview()
{
    if (!_document.save())
    {
        return;
    }

    const std::vector<std::string> words = {"--data", filePath(EditorDataPath()).string(), "--preview-map",
                                            MCWindows1252::Utf8Of(_document.missionName().GetString())};

    if (!_options.startGame || !_options.startGame(words))
    {
        CString message;
        message.Format(IDS_PREVIEW_NOT_STARTED, GAME_NAME);
        AfxMessageBox(message, MB_OK | MB_ICONERROR);
    }
}

void MainWindow::showProblems()
{
    part("problems").SetClass("hidden", false);
    _ui->update();
    _problems->focus();
    keepSettings();
}

std::optional<CString> MainWindow::askPath()
{
    SaveBox box(_document);
    return runBox(box) ? std::optional(box.path()) : std::nullopt;
}

void MainWindow::showObjectives(uint32_t command)
{
    const int32_t side =
        command == ID_MISSION_OBJECTIVES_TEAM_2 ? SideObjectivesEdit::TEAM_2 : SideObjectivesEdit::TEAM_1;
    ObjectivesBox box(*this, *_document.map, side, menuTextOf(_menus, command).c_str());

    if (runBox(box) && box.isChanged())
    {
        boxChangedMap();
    }
}

void MainWindow::showEvents()
{
    EventsBox box(*_document.map, *this);

    if (runBox(box) && box.isMapChanged())
    {
        boxChangedMap();
    }
}

void MainWindow::showUnitSettings(MoverObject& unit)
{
    UnitSettingsBox box(*this, *_document.map, unit);

    // A step to undo marks the map itself.
    if (runBox(box))
    {
        _map->showChanges();
        _tactical->refresh();
    }
}

void MainWindow::boxChangedMap()
{
    _document.SetModifiedFlag(TRUE);
    _map->showChanges();
    _tactical->refresh();
}

bool MainWindow::hasCommand(uint32_t command)
{
    constexpr uint32_t OWN_COMMANDS[] = {
        ID_FILE_NEW,
        ID_APP_ABOUT,
        ID_FILE_OPEN,
        ID_FILE_SAVE,
        ID_FILE_SAVE_AS,
        ID_FILE_SAVE_MAP_ONLY,
        ID_APP_EXIT,
        ID_EDIT_SEARCH_FEATURES,
        ID_VIEW_TACTICAL_MAP,
        ID_VIEW_MAP_FEATURES_PALETTE,
        ID_VIEW_MAIN_TOOLBAR,
        ID_VIEW_STANDARD_TOOLBAR,
        ID_VIEW_DARK_THEME,
        ID_HELP,
        ID_MISSION_OBJECTIVES_TEAM_1,
        ID_MISSION_OBJECTIVES_TEAM_2,
        ID_MISSION_EVENTS,
        ID_FILE_WRITE_DISTRIBUTION_FILE_DPK,
        ID_FILE_CAMPAIGN,
        ID_EDIT_FIND,
        ID_VIEW_PROBLEMS,
        ID_MISSION_PREVIEW,
        IDS_ASSIGN_A_SPECIFIC_HEIGHT,
        ID_UNIT_SETTINGS,
        ID_BUILDING_SETTINGS,
        ID_DROP_ZONE_SETTINGS,
    };

    return std::ranges::contains(OWN_COMMANDS, command) || isMissionBox(command) || MapPanel::hasCommand(command);
}

void MainWindow::showGuide()
{
    // A script opens no browser.
    if (_options.isHidden || !SDL_OpenURL(guideAddress(GuideTopic::All).c_str()))
    {
        showMessageBox(guideNotOpenedText(GuideTopic::All).c_str(), resourceText(IDS_MCEDITOR),
                       MB_OK | MB_ICONINFORMATION);
    }
}

void MainWindow::setHeight()
{
    HeightBox box(*_document.map, [this] { _map->showChanges(); });
    runBox(box);
    mapWasChanged();
}

bool MainWindow::isFieldCommand(uint32_t command) const
{
    return _ui->isTyping() && fieldKeyOf(command).has_value();
}

void MainWindow::doCommand(uint32_t command)
{
    if (isFieldCommand(command))
    {
        _ui->typeInField([&] { _ui->context().ProcessKeyDown(*fieldKeyOf(command), Rml::Input::KM_CTRL); });
        return;
    }

    // As in Windows' editor a stroke's end is waited for, but for what closes the window: that ends it.
    if (!stateOf(command).isEnabled || (command != ID_APP_EXIT && !_map->canTake(command)))
    {
        return;
    }

    if (command - ID_FILE_MRU_FIRST < _recentHere.size())
    {
        openRecent(command - ID_FILE_MRU_FIRST);
        return;
    }

    if (isMissionBox(command))
    {
        openMissionBox(command, _document, [this](WindowBox& box) { return runBox(box); });
        return;
    }

    switch (command)
    {
        case ID_FILE_NEW:
        {
            if (_document.mayGo())
            {
                chooseEditor(false);
            }

            break;
        }
        case ID_FILE_OPEN:
            open(_isMatch, false);
            break;
        case ID_APP_ABOUT:
        {
            AboutBox box;
            runBox(box);
            break;
        }
        case ID_FILE_SAVE:
            _document.save();
            break;
        case ID_FILE_SAVE_AS:
            _document.saveAs();
            break;
        case ID_FILE_SAVE_MAP_ONLY:
            _document.saveGround();
            break;
        case ID_FILE_WRITE_DISTRIBUTION_FILE_DPK:
            writeDistributionFile();
            break;
        case ID_FILE_CAMPAIGN:
            showCampaign();
            break;
        case ID_MISSION_PREVIEW:
            preview();
            break;
        case ID_APP_EXIT:
            close();
            break;
        case ID_EDIT_FIND:
            _find->open(*_map, _document);
            break;
        case ID_EDIT_SEARCH_FEATURES:
        {
            part("features").SetClass("hidden", false);
            _library->startSearch();
            break;
        }
        case ID_HELP:
            showGuide();
            break;
        case IDS_ASSIGN_A_SPECIFIC_HEIGHT:
            setHeight();
            break;
        case ID_MISSION_OBJECTIVES_TEAM_1:
        case ID_MISSION_OBJECTIVES_TEAM_2:
            showObjectives(command);
            break;
        case ID_MISSION_EVENTS:
            showEvents();
            break;
        case ID_UNIT_SETTINGS:
        {
            if (MoverObject* const unit = _map->unitOfMenu(); unit != nullptr)
            {
                showUnitSettings(*unit);
            }

            break;
        }
        case ID_BUILDING_SETTINGS:
        {
            if (const MCOptionalRef<EditorObject> building = _map->buildingOfMenu(); building.has_value())
            {
                BuildingSettingsBox box(*_document.map, *building, [this](WindowBox& shown) { return runBox(shown); });
                runBox(box);
            }

            break;
        }
        case ID_DROP_ZONE_SETTINGS:
        {
            DropZoneSettingsBox box(*_document.map);

            if (runBox(box))
            {
                _map->showChanges();
                mapWasChanged();
            }

            break;
        }
        case ID_VIEW_TACTICAL_MAP:
        case ID_VIEW_MAP_FEATURES_PALETTE:
        case ID_VIEW_PROBLEMS:
        case ID_VIEW_MAIN_TOOLBAR:
        case ID_VIEW_STANDARD_TOOLBAR:
            togglePane(command);
            break;
        case ID_VIEW_DARK_THEME:
        {
            _settings.isDark = !_ui->isDark();
            _options.isDark.reset();
            useTheme();
            keepSettings();
            break;
        }
        default:
            _map->doCommand(command);
            break;
    }
}

void MainWindow::mapGoes()
{
    _map->letGo();
    _tactical->drop();
    _isMatch = false;
}

void MainWindow::mapOpened(bool isMatch)
{
    _isMatch = isMatch;
    _library->endSearch();
    _pieces.start(isMatch);
    _map->start();
    _tactical->refresh();
    // Find starts again with another map.
    _find->close();
    _problemsWatch = {};
    showMenus();
}

void MainWindow::mapNamed(const std::filesystem::path& file)
{
    _settings.addRecent(file);
    keepSettings();
    showMenus();
}

void MainWindow::takeBuilding(int32_t id, int32_t side)
{
    if (_document.map != nullptr)
    {
        _map->pickBuilding(id, side);
    }
}

void MainWindow::takeUnit(int32_t id, int32_t sideAndVariant)
{
    if (_document.map != nullptr)
    {
        _map->pickUnit(id, sideAndVariant);
    }
}

void MainWindow::drawFindMarks(const POINT& viewOrigin, HDC dc, const SIZE& size, int32_t zoom)
{
    _find->drawMarks(viewOrigin, dc, size, zoom);
}

void MainWindow::addFindMarks(DrawnState& state)
{
    _find->addMarks(state);
}

void MainWindow::tellOfMap(const CString& message)
{
    showMessageBox(message, resourceText(IDS_MCEDITOR), MB_OK);
}
