#include "stdafx.h"
#include "window/WindowScript.h"
#include "EditorFiles.h"
#include "EditorPath.h"
#include "platform/MCWindows1252.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>

#include <format>
#include <fstream>
#include <ostream>
#include <sstream>

namespace
{
    constexpr std::string_view PLACES = " to ";
    constexpr std::string_view CELL_PLACE = "cell ";
    constexpr std::string_view PIECE_PLACE = "piece ";
    constexpr std::string_view LINE_PLACE = "line ";
    /// <summary>The class of a list's lines.</summary>
    constexpr char LINE_CLASS[] = "line";
    constexpr std::string_view PATH_SEPARATOR = " > ";
    /// <summary>The system's box for a file, cancelled.</summary>
    constexpr std::string_view NO_FILE = "none";
    constexpr std::string_view COMMAND_KEY = "Cmd+";
    constexpr std::string_view SHIFT_KEY = "Shift+";
    constexpr std::string_view ALT_KEY = "Alt+";
#ifdef __APPLE__
    constexpr SDL_Keymod COMMAND_HELD = SDL_KMOD_LGUI;
#else
    constexpr SDL_Keymod COMMAND_HELD = SDL_KMOD_LCTRL;
#endif

    struct AnswerWord
    {
        std::string_view word;
        int answer;
    };

    constexpr AnswerWord ANSWERS[] = {{"yes", IDYES}, {"no", IDNO}, {"cancel", IDCANCEL}, {"ok", IDOK}};

    std::string trimmed(std::string_view text)
    {
        const size_t first = text.find_first_not_of(" \t\r");
        return first == std::string_view::npos
                   ? std::string()
                   : std::string(text.substr(first, text.find_last_not_of(" \t\r") - first + 1));
    }

    /// <summary>Takes the first word off <paramref name="text"/>.</summary>
    std::string takeWord(std::string& text)
    {
        const size_t end = (std::min)(text.find(' '), text.size());
        std::string word = text.substr(0, end);
        text = trimmed(std::string_view(text).substr(end));
        return word;
    }

    /// <summary>Takes the word <paramref name="word"/> off the end of <paramref name="text"/>.</summary>
    bool takeLast(std::string& text, std::string_view word)
    {
        if (!text.ends_with(" " + std::string(word)))
        {
            return false;
        }

        text = trimmed(std::string_view(text).substr(0, text.size() - word.size()));
        return true;
    }

    std::optional<SDL_FPoint> pairOf(std::string_view text)
    {
        const size_t comma = text.find(',');

        if (comma == std::string_view::npos)
        {
            return std::nullopt;
        }

        const auto first = numberOf(trimmed(text.substr(0, comma)));
        const auto second = numberOf(trimmed(text.substr(comma + 1)));
        return first.has_value() && second.has_value() ? std::optional(SDL_FPoint{*first, *second}) : std::nullopt;
    }

    /// <summary>The line of a list "#ID TEXT" names: the first in view with the text in it; null for none.</summary>
    Rml::Element* lineAt(MainWindow& window, std::string place)
    {
        const std::string id = takeWord(place);
        Rml::Element* list = window.find(id.substr((std::min)(id.size(), size_t{1})));
        Rml::ElementList lines;

        if (list != nullptr)
        {
            list->GetElementsByClassName(lines, LINE_CLASS);
        }

        const auto line =
            std::ranges::find_if(lines, [&place](const Rml::Element* shown)
                                 { return shown->GetInnerRML().contains(uiText(std::string_view(place))); });
        return line != lines.end() ? *line : nullptr;
    }

    /// <summary>The names of Map Features' pictures of style class <paramref name="style"/> that are wholly in view.</summary>
    std::string tilesOf(MainWindow& window, const std::string& style)
    {
        const auto topOf = [](Rml::Element& element) { return element.GetAbsoluteOffset(Rml::BoxArea::Border).y; };
        const auto bottomOf = [&](Rml::Element& element)
        { return topOf(element) + element.GetBox().GetSize(Rml::BoxArea::Border).y; };
        Rml::Element* grid = window.find("library-tiles");
        Rml::ElementList tiles;
        std::string names;

        if (grid != nullptr)
        {
            grid->QuerySelectorAll(tiles, std::format(".tile.{}", style));
        }

        for (Rml::Element* tile : tiles)
        {
            if (topOf(*tile) >= topOf(*grid) && bottomOf(*tile) <= bottomOf(*grid))
            {
                names += (names.empty() ? "" : ", ") + tile->GetAttribute<Rml::String>("title", "");
            }
        }

        return names;
    }

    /// <summary>The file <paramref name="name"/>, of the game's folder unless it says another.</summary>
    std::filesystem::path gameFile(const std::string& name)
    {
        const std::filesystem::path file = name;
        return file.is_absolute() ? file : filePath(EditorDataPath() + "\\" + name.c_str());
    }

    /// <summary>The element a script's place names; null for none.</summary>
    Rml::Element* elementAt(MainWindow& window, const std::string& place)
    {
        if (place.starts_with(PIECE_PLACE))
        {
            const std::optional<size_t> piece =
                window.library().indexOf(std::string_view(place).substr(PIECE_PLACE.size()));
            return piece.has_value() ? window.library().elementOf(*piece) : nullptr;
        }

        if (place.starts_with('#'))
        {
            return window.find(place.substr(1));
        }

        if (place.starts_with(LINE_PLACE))
        {
            return lineAt(window, place.substr(LINE_PLACE.size()));
        }

        const bool isQuoted = place.size() > 2 && place.starts_with('"') && place.ends_with('"');
        return isQuoted ? window.findButton(place.substr(1, place.size() - 2)) : nullptr;
    }

    /// <summary>Whether all of <paramref name="element"/>, if it's there, is in the window and in what it scrolls in.</summary>
    bool isInView(Rml::Element* element)
    {
        if (element == nullptr || !element->IsVisible(true))
        {
            return false;
        }

        // What a list scrolls to is laid out between the pixels.
        constexpr float ROUNDING = 1.0f;
        const Rml::Vector2f start = element->GetAbsoluteOffset(Rml::BoxArea::Border);
        const Rml::Vector2f end = start + element->GetBox().GetSize(Rml::BoxArea::Border);
        const auto isWithin = [&](Rml::Vector2f from, Rml::Vector2f size)
        {
            return start.x >= from.x - ROUNDING && start.y >= from.y - ROUNDING &&
                   end.x <= from.x + size.x + ROUNDING && end.y <= from.y + size.y + ROUNDING;
        };

        for (Rml::Element* parent = element->GetParentNode(); parent != nullptr; parent = parent->GetParentNode())
        {
            if (parent->GetComputedValues().overflow_y() != Rml::Style::Overflow::Visible &&
                !isWithin(parent->GetAbsoluteOffset(Rml::BoxArea::Padding),
                          parent->GetBox().GetSize(Rml::BoxArea::Padding)))
            {
                return false;
            }
        }

        return isWithin({}, Rml::Vector2f(element->GetContext()->GetDimensions()));
    }

    /// <summary>A place of the script in the window's pixels.</summary>
    std::expected<SDL_FPoint, std::string> pixelOf(MainWindow& window, const std::string& place)
    {
        if (place.starts_with(CELL_PLACE))
        {
            const auto cell = pairOf(std::string_view(place).substr(CELL_PLACE.size()));

            if (!cell.has_value() || window.mapDocument().map == nullptr)
            {
                return std::unexpected(std::format("there is no {}", place));
            }

            const SDL_FPoint point =
                window.mapPanel().pointOfCell(static_cast<int32_t>(cell->x), static_cast<int32_t>(cell->y));

            if (!window.mapPanel().contains(point))
            {
                return std::unexpected(std::format("{} isn't in view", place));
            }

            return point;
        }

        if (const auto point = pairOf(place); point.has_value())
        {
            const float scale = window.scale();
            return SDL_FPoint{point->x * scale, point->y * scale};
        }

        Rml::Element* element = elementAt(window, place);

        if (element == nullptr || !element->IsVisible(true))
        {
            return std::unexpected(std::format("there is no {} in the window", place));
        }

        const Rml::Vector2f middle =
            element->GetAbsoluteOffset(Rml::BoxArea::Border) + element->GetBox().GetSize(Rml::BoxArea::Border) / 2.0f;
        return SDL_FPoint{middle.x, middle.y};
    }

    /// <summary>The same as SDL's events have it.</summary>
    std::expected<SDL_FPoint, std::string> pointOf(MainWindow& window, const std::string& place)
    {
        return pixelOf(window, place)
            .transform([density = window.density()](const SDL_FPoint& pixel)
                       { return SDL_FPoint{pixel.x / density, pixel.y / density}; });
    }

    void push(SDL_Event event)
    {
        SDL_PushEvent(&event);
    }

    void moveTo(SDL_FPoint point)
    {
        SDL_Event event{};
        event.motion = {.type = SDL_EVENT_MOUSE_MOTION, .x = point.x, .y = point.y};
        push(event);
    }

    void pressAt(SDL_FPoint point, uint8_t button, bool isDown, uint8_t clicks = 1)
    {
        SDL_Event event{};
        event.button = {.type = isDown ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP,
                        .button = button,
                        .down = isDown,
                        .clicks = clicks,
                        .x = point.x,
                        .y = point.y};
        push(event);
    }

    /// <summary>The keys the script writes as Windows' menus do ("Del", "F1", "Up Arrow"), by SDL's names.</summary>
    SDL_Keycode keyNamed(const std::string& name)
    {
        constexpr std::pair<std::string_view, SDL_Keycode> NAMES[] = {
            {"Del", SDLK_DELETE},      {"Enter", SDLK_RETURN},    {"Esc", SDLK_ESCAPE},        {"Up Arrow", SDLK_UP},
            {"Down Arrow", SDLK_DOWN}, {"Left Arrow", SDLK_LEFT}, {"Right Arrow", SDLK_RIGHT},
        };

        const auto* known = std::ranges::find(NAMES, name, &std::pair<std::string_view, SDL_Keycode>::first);
        return known != std::end(NAMES) ? known->second : SDL_GetKeyFromName(name.c_str());
    }

    std::expected<void, std::string> pressKey(std::string keys)
    {
        SDL_Keymod held = SDL_KMOD_NONE;
        const auto take = [&](std::string_view name, SDL_Keymod with)
        {
            if (keys.starts_with(name) && keys.size() > name.size())
            {
                keys.erase(0, name.size());
                held |= with;
            }
        };

        take(COMMAND_KEY, COMMAND_HELD);
        take(SHIFT_KEY, SDL_KMOD_LSHIFT);
        take(ALT_KEY, SDL_KMOD_LALT);
        const SDL_Keycode key = keyNamed(keys);

        if (key == SDLK_UNKNOWN)
        {
            return std::unexpected(std::format("there is no key {}", keys));
        }

        for (const bool isDown : {true, false})
        {
            SDL_Event event{};
            event.key = {.type = isDown ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP,
                         .scancode = SDL_GetScancodeFromKey(key, nullptr),
                         .key = key,
                         .mod = held,
                         .down = isDown};
            push(event);
        }

        return {};
    }

    /// <summary>The menus' item at <paramref name="path"/> ("Edit > Undo"); 0 for none.</summary>
    uint32_t commandAt(const std::vector<MenuEntry>& menus, std::string_view path)
    {
        const size_t end = path.find(PATH_SEPARATOR);
        const std::string_view name = path.substr(0, end);

        for (const MenuEntry& entry : menus)
        {
            if (entry.text == name)
            {
                return end == std::string_view::npos
                           ? entry.command
                           : commandAt(entry.entries, path.substr(end + PATH_SEPARATOR.size()));
            }
        }

        return 0;
    }
}

std::expected<std::unique_ptr<WindowScript>, std::string> WindowScript::read(const std::filesystem::path& file,
                                                                             std::ostream& out)
{
    std::ifstream stream(file);
    std::stringstream text;
    text << stream.rdbuf();

    if (!stream)
    {
        return std::unexpected(std::format("The script {} can't be read.", file.string()));
    }

    return std::make_unique<WindowScript>(text.str(), out);
}

WindowScript::WindowScript(const std::string& text, std::ostream& out) : _out(out)
{
    std::istringstream lines(text);
    std::string line;

    for (size_t number = 1; std::getline(lines, line); number++)
    {
        if (std::string rest = trimmed(line); !rest.empty() && rest != "#" && !rest.starts_with("# "))
        {
            std::string verb = takeWord(rest);
            _steps.push_back({.line = number, .verb = std::move(verb), .rest = std::move(rest)});
        }
    }
}

void WindowScript::fail(size_t line, const std::string& what)
{
    if (!_failure.has_value())
    {
        _failure = std::format("line {}: {}", line, what);
    }
}

size_t WindowScript::stepLine() const
{
    return _next > 0 ? _steps[_next - 1].line : 0;
}

void WindowScript::step(MainWindow& window)
{
    if (_failure.has_value() || _next >= _steps.size())
    {
        window.stop();
        return;
    }

    // A step may open a box, and the steps after it come from within it.
    const Step step = _steps[_next++];

    if (const Done done = run(window, step); !done)
    {
        fail(step.line, done.error());
    }
}

WindowScript::Done WindowScript::run(MainWindow& window, const Step& step)
{
    if (step.verb == "menu")
    {
        const uint32_t command = commandAt(window.menus(), step.rest);

        if (command == 0 || !window.stateOf(command).isEnabled)
        {
            return std::unexpected(
                std::format("the menus {} {}", command == 0 ? "have no" : "can't be used now for", step.rest));
        }

        window.doCommand(command);
        return {};
    }

    if (step.verb == "key")
    {
        return pressKey(step.rest);
    }

    if (step.verb == "type")
    {
        SDL_Event event{};
        // Its text is read before the next step comes.
        event.text = {.type = SDL_EVENT_TEXT_INPUT, .text = _steps[_next - 1].rest.c_str()};
        push(event);
        return {};
    }

    if (step.verb == "hold")
    {
        const bool isShift = step.rest == "Shift";

        if (!isShift && step.rest != "Cmd" && step.rest != "none")
        {
            return std::unexpected(std::format("there is no key {} to hold", step.rest));
        }

        SDL_SetModState(isShift ? SDL_KMOD_LSHIFT : step.rest == "Cmd" ? COMMAND_HELD : SDL_KMOD_NONE);
        return {};
    }

    if (step.verb == "click")
    {
        return click(window, step.rest);
    }

    if (step.verb == "move")
    {
        const auto point = pointOf(window, step.rest);

        if (!point)
        {
            return std::unexpected(point.error());
        }

        moveTo(*point);
        return {};
    }

    if (const bool isPress = step.verb == "press"; isPress || step.verb == "release")
    {
        const auto point = pointOf(window, step.rest);

        if (!point)
        {
            return std::unexpected(point.error());
        }

        moveTo(*point);
        pressAt(*point, SDL_BUTTON_LEFT, isPress);
        return {};
    }

    if (step.verb == "choose")
    {
        return choose(window, step.rest);
    }

    if (step.verb == "drag")
    {
        return drag(window, step.rest);
    }

    if (step.verb == "wheel")
    {
        return wheel(window, step.rest);
    }

    if (step.verb == "pinch")
    {
        return pinch(window, step.rest);
    }

    if (step.verb == "answer")
    {
        const auto* answer = std::ranges::find(ANSWERS, step.rest, &AnswerWord::word);

        if (answer == std::end(ANSWERS))
        {
            return std::unexpected(std::format("there is no answer {}", step.rest));
        }

        _answers.push_back(answer->answer);
        return {};
    }

    if (step.verb == "file")
    {
        _files.push_back(step.rest);
        return {};
    }

    if (step.verb == "start")
    {
        window.startUp();
        return {};
    }

    if (step.verb == "later")
    {
        constexpr float MILLISECONDS = 1000.0f;
        const std::optional<float> seconds = numberOf(step.rest);

        if (!seconds.has_value() || *seconds < 0.0f)
        {
            return std::unexpected("the time to pass is a number of seconds");
        }

        window.passTime(static_cast<uint64_t>(*seconds * MILLISECONDS));
        return {};
    }

    if (step.verb == "copy")
    {
        return copy(step.rest);
    }

    if (step.verb == "expect")
    {
        return expect(window, step.rest);
    }

    if (step.verb == "wait")
    {
        return wait(window, step.rest);
    }

    if (step.verb == "picture")
    {
        return window.writePicture(step.rest);
    }

    if (step.verb == "menus")
    {
        _out << window.menuBarText();
        return {};
    }

    return std::unexpected(std::format("there is no step {}", step.verb));
}

WindowScript::Done WindowScript::wait(MainWindow& window, const std::string& rest)
{
    constexpr uint64_t LONGEST_WAIT = 120000;

    constexpr std::string_view GONE = "gone #";
    constexpr std::string_view SEEN = "seen ";
    const bool isForGone = rest.starts_with(GONE);
    const bool isForSeen = rest.starts_with(SEEN);

    if (rest != "tactical" && !isForGone && !isForSeen)
    {
        return std::unexpected(std::format("there is nothing to wait for named {}", rest));
    }

    if (isForGone   ? window.find(rest.substr(GONE.size())) == nullptr
        : isForSeen ? isInView(elementAt(window, rest.substr(SEEN.size())))
                    : window.tactical().isHd())
    {
        _waitEnds.reset();
        return {};
    }

    const uint64_t now = SDL_GetTicks();
    _waitEnds = _waitEnds.value_or(now + LONGEST_WAIT);

    if (now >= *_waitEnds)
    {
        return std::unexpected(isForGone   ? std::format("{} is still there", rest.substr(GONE.size() - 1))
                               : isForSeen ? std::format("{} isn't in view", rest.substr(SEEN.size()))
                                           : "the tactical map isn't drawn in HD");
    }

    // The same step comes next.
    _next--;
    return {};
}

WindowScript::Done WindowScript::click(MainWindow& window, std::string rest)
{
    const bool isRight = takeLast(rest, "right");
    const bool isDouble = takeLast(rest, "double");
    const auto point = pointOf(window, rest);

    if (!point)
    {
        return std::unexpected(point.error());
    }

    const auto button = static_cast<uint8_t>(isRight ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT);
    moveTo(*point);

    for (uint8_t clicks = 1; clicks <= (isDouble ? 2 : 1); clicks++)
    {
        pressAt(*point, button, true, clicks);
        pressAt(*point, button, false, clicks);
    }

    return {};
}

WindowScript::Done WindowScript::choose(MainWindow& window, std::string rest)
{
    const std::string id = takeWord(rest);
    auto* const list = rmlui_dynamic_cast<Rml::ElementFormControlSelect*>(elementAt(window, id));

    if (list == nullptr)
    {
        return std::unexpected(std::format("the window has no list {}", id));
    }

    const std::string text = uiText(std::string_view(rest));

    for (int i = 0; i < list->GetNumOptions(); i++)
    {
        if (list->GetOption(i)->GetInnerRML() == text)
        {
            list->SetSelection(i);
            return {};
        }
    }

    return std::unexpected(std::format("{} has no {}", id, rest));
}

WindowScript::Done WindowScript::drag(MainWindow& window, const std::string& rest)
{
    const size_t middle = rest.find(PLACES);

    if (middle == std::string::npos)
    {
        return std::unexpected("a drag goes from a place to a place");
    }

    const auto start = pointOf(window, trimmed(std::string_view(rest).substr(0, middle)));
    const auto end = pointOf(window, trimmed(std::string_view(rest).substr(middle + PLACES.size())));

    if (!start || !end)
    {
        return std::unexpected(!start ? start.error() : end.error());
    }

    moveTo(*start);
    pressAt(*start, SDL_BUTTON_LEFT, true);
    moveTo(*end);
    pressAt(*end, SDL_BUTTON_LEFT, false);
    return {};
}

std::expected<std::pair<SDL_FPoint, float>, std::string> WindowScript::placeAndTurn(MainWindow& window,
                                                                                    const std::string& rest)
{
    const size_t last = rest.rfind(' ');
    const auto turn = last != std::string::npos ? numberOf(trimmed(std::string_view(rest).substr(last))) : std::nullopt;

    if (!turn.has_value())
    {
        return std::unexpected("the wheel and a pinch are at a place, by a number");
    }

    const auto point = pointOf(window, trimmed(std::string_view(rest).substr(0, last)));
    return point ? std::expected<std::pair<SDL_FPoint, float>, std::string>({*point, *turn})
                 : std::unexpected(point.error());
}

WindowScript::Done WindowScript::wheel(MainWindow& window, const std::string& rest)
{
    const auto asked = placeAndTurn(window, rest);

    if (!asked)
    {
        return std::unexpected(asked.error());
    }

    const auto& [point, turn] = *asked;
    moveTo(point);
    SDL_Event event{};
    event.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .y = turn, .mouse_x = point.x, .mouse_y = point.y};
    push(event);
    return {};
}

WindowScript::Done WindowScript::pinch(MainWindow& window, const std::string& rest)
{
    // The first move is given with the place, the ones after it by commas.
    const size_t last = (std::min)(rest.rfind(' '), rest.size());
    const size_t more = (std::min)(rest.find(',', last), rest.size());
    const auto asked = placeAndTurn(window, rest.substr(0, more));

    if (!asked)
    {
        return std::unexpected(asked.error());
    }

    std::vector<std::pair<SDL_EventType, float>> moves = {{SDL_EVENT_PINCH_BEGIN, 0.0f},
                                                          {SDL_EVENT_PINCH_UPDATE, asked->second}};

    for (size_t at = more; at < rest.size(); at = (std::min)(rest.find(',', at + 1), rest.size()))
    {
        const size_t end = rest.find(',', at + 1);
        const auto by = numberOf(trimmed(std::string_view(rest).substr(at + 1, end - at - 1)));

        if (!by.has_value())
        {
            return std::unexpected("a pinch's moves are numbers");
        }

        moves.emplace_back(SDL_EVENT_PINCH_UPDATE, *by);
    }

    moves.emplace_back(SDL_EVENT_PINCH_END, 0.0f);
    moveTo(asked->first);

    for (const auto& [type, by] : moves)
    {
        SDL_Event event{};
        event.pinch = {.type = type, .scale = by};
        push(event);
    }

    return {};
}

WindowScript::Done WindowScript::copy(const std::string& rest)
{
    const size_t middle = rest.find(PLACES);

    if (middle == std::string::npos)
    {
        return std::unexpected("a file is copied to another");
    }

    std::error_code error;
    std::filesystem::copy_file(gameFile(trimmed(std::string_view(rest).substr(0, middle))),
                               gameFile(trimmed(std::string_view(rest).substr(middle + PLACES.size()))),
                               std::filesystem::copy_options::overwrite_existing, error);
    return error ? std::unexpected(std::format("{} can't be copied: {}", rest, error.message())) : Done();
}

WindowScript::Done WindowScript::expect(MainWindow& window, const std::string& rest)
{
    std::string text = rest;
    const std::string what = takeWord(text);
    std::string shown;

    if (what == "menu")
    {
        const std::string state = takeWord(text);
        const uint32_t command = commandAt(window.menus(), text);

        if (command == 0)
        {
            return std::unexpected(std::format("the menus have no {}", text));
        }

        const MenuItemState is = window.stateOf(command);
        const bool isSo = state == "checked" ? is.isChecked : is.isEnabled == (state == "on");
        return isSo ? Done() : std::unexpected(std::format("{} isn't {}", text, state));
    }

    if (what == "file" || what == "no-file")
    {
        const bool isThere = std::filesystem::exists(gameFile(text));
        return isThere == (what == "file")
                   ? Done()
                   : std::unexpected(std::format("the game's folder has {} {}", isThere ? "a" : "no", text));
    }

    if (what == "seen")
    {
        return isInView(elementAt(window, text)) ? Done() : std::unexpected(std::format("{} isn't in view", text));
    }

    if (what == "tile")
    {
        const std::string style = takeWord(text);
        shown = tilesOf(window, style);
        return shown == uiText(std::string_view(text))
                   ? Done()
                   : std::unexpected(
                         std::format("the pictures that are {} are \"{}\", not \"{}\"", style, shown, text));
    }

    if (what == "title")
    {
        shown = window.title();
    }
    else if (what == "pointer")
    {
        // The system's, or the one the map draws.
        shown = SDL_CursorVisible() ? "system" : "map";
    }
    else if (what == "status")
    {
        shown = window.statusText();
    }
    else if (what == "message")
    {
        shown = _lastMessage;
    }
    else if (what == "text" || what == "value" || what == "class" || what == "whole")
    {
        const std::string id = takeWord(text);
        Rml::Element* element = window.find(id.substr((std::min)(id.size(), size_t{1})));

        if (element == nullptr)
        {
            return std::unexpected(std::format("the window has no {}", id));
        }

        if (what == "whole")
        {
            return element->GetScrollWidth() <= element->GetClientWidth()
                       ? Done()
                       : std::unexpected(std::format("{} is cut: \"{}\"", id, element->GetInnerRML()));
        }

        shown = what == "text"    ? element->GetInnerRML()
                : what == "value" ? element->GetAttribute<Rml::String>("value", "")
                                  : " " + element->GetClassNames() + " ";
        // A class is a word of its own.
        text = what == "class" ? " " + text + " " : text;
    }
    else
    {
        return std::unexpected(std::format("nothing is known of {}", what));
    }

    return shown.contains(text) ? Done()
                                : std::unexpected(std::format("the {} is \"{}\", without \"{}\"", what, shown, text));
}

std::optional<std::filesystem::path> WindowScript::chooseFile(const SaveAsked& asked)
{
    const std::string proposed = asked.file.string();
    _out << "file: " << proposed << " (" << asked.kind << ")\n";

    if (_files.empty())
    {
        fail(stepLine(), std::format("the editor asks for a file, and the script has none: {}", proposed));
        return std::nullopt;
    }

    const std::string file = _files.front();
    _files.pop_front();
    return file != NO_FILE ? std::optional(gameFile(file)) : std::nullopt;
}

int WindowScript::answer(const EditorMessage& message)
{
    _lastMessage = MCWindows1252::Utf8Of(message.text.GetString());
    _out << "message: " << _lastMessage << '\n';

    if (_answers.empty())
    {
        fail(stepLine(), std::format("the editor asks, and the script has no answer: {}", _lastMessage));
        // None at all to a question of yes or no, as to a box that can't be shown: No may lose something.
        return (message.style & MB_TYPEMASK) == MB_YESNO ? 0 : (message.style & MB_TYPEMASK) == MB_OK ? IDOK : IDCANCEL;
    }

    const int answer = _answers.front();
    _answers.pop_front();
    return answer;
}
