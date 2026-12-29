#include "stdafx.h"
#include "window/PickList.h"
#include "EditorText.h"
#include "network/MCNameSearch.h"
#include "window/WindowBox.h"
#include "window/WindowNumbers.h"

#include <format>
#include <iterator>
#include <numeric>
#include <utility>

namespace
{
    /// <summary>A line, in points.</summary>
    constexpr float LINE_HEIGHT = 24.0f;
    /// <summary>After the list's own act, a press on a line's check box.</summary>
    constexpr std::string_view TICK_ACT = "-tick";

    /// <summary>Whether the key that adds to what's picked is held: Command on the Mac, Control elsewhere.</summary>
    bool isAddHeld()
    {
#ifdef __APPLE__
        return (SDL_GetModState() & SDL_KMOD_GUI) != 0;
#else
        return (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
#endif
    }

    bool isShiftHeld()
    {
        return (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
    }
}

void PickList::attach(Rml::Element& element, std::span<const Column> columns, bool picksMany)
{
    _act = element.GetId();
    _picksMany = picksMany;
    std::ranges::transform(columns, std::back_inserter(_shares), &Column::share);
    element.SetInnerRML("<div class=\"heads\"></div><div class=\"list\"></div><div class=\"empty\"></div>");
    _heads = element.GetChild(0);
    _list = element.GetChild(1);
    _empty = element.GetChild(2);
    std::string heads;

    for (size_t column = 0; column < columns.size(); column++)
    {
        heads += columns[column].title != 0 ? cellOf(column, uiText(resourceText(columns[column].title))) : "";
    }

    _heads->SetInnerRML(heads);
    _heads->SetClass("hidden", heads.empty());
    _heads->SetClass("shown", !heads.empty());
    _empty->SetClass("hidden", true);
    _area.attach(*_list, _act, [this](size_t at) { return thingOf(at); });
}

void PickList::setEmptyText(const CString& text)
{
    _empty->SetInnerRML(uiText(text));
}

std::string PickList::cellOf(size_t column, const std::string& rml) const
{
    return std::format("<div style=\"flex: {} 1 0;\">{}</div>", _shares[column], rml);
}

ScrollThing PickList::thingOf(size_t at) const
{
    const Line& line = shownLine(at);
    std::string rml;

    if (line.tick.has_value())
    {
        rml = std::format("<div class=\"tick check{}\" act=\"{}{}\" value=\"{}\"><div class=\"square\"><img "
                          "src=\"sign:6\"/></div></div>",
                          *line.tick ? " on" : "", _act, TICK_ACT, line.key);
    }

    if (line.sign.has_value())
    {
        rml += std::format("<div class=\"sign\">{}</div>", signRml(*line.sign));
    }

    for (size_t column = 0; column < line.texts.size(); column++)
    {
        rml += cellOf(column, uiText(line.texts[column]));
    }

    return {.classes = std::format("line{}{}", line.isHeading ? " heading" : "", isPicked(line.key) ? " on" : ""),
            .rml = std::move(rml)};
}

bool PickList::isSearching() const
{
    return _typed.find_first_not_of(' ') != std::string::npos;
}

std::vector<size_t> PickList::found() const
{
    if (!isSearching())
    {
        std::vector<size_t> all(_lines.size());
        std::iota(all.begin(), all.end(), size_t{0});
        return all;
    }

    std::vector<MCSearchName> names;
    std::ranges::transform(_lines, std::back_inserter(names),
                           [](const Line& line)
                           {
                               return MCSearchName{.Name = MCWindows1252::Utf8Of(line.texts.front().GetString()),
                                                   .Kind = MCWindows1252::Utf8Of(line.kind.GetString())};
                           });
    return MCSearchNames(names, _typed);
}

void PickList::list(std::vector<size_t> shown, const std::vector<size_t>& picks)
{
    const size_t before = _area.count();
    const bool areSame = before == shown.size() && shown == _shown;
    _shown = std::move(shown);
    pickNone();

    for (size_t at = 0; at < _shown.size(); at++)
    {
        if (std::ranges::contains(picks, shownLine(at).key))
        {
            _picks.push_back(shownLine(at).key);
            _first = _last = shownLine(at).key;
        }
    }

    _empty->SetClass("hidden", !_shown.empty() || _empty->GetInnerRML().empty());

    // The same lines stay where they are, wherever the list is scrolled to: only their texts may be new.
    if (areSame)
    {
        _area.refresh();
        return;
    }

    _area.setLines(_shown.size(), LINE_HEIGHT);
    _area.scrollToTop();
    _toShow = _last.has_value() ? placeOf(*_last) : std::nullopt;
}

void PickList::setLines(std::vector<Line> lines)
{
    const std::vector<size_t> picks = _picks;
    // Other lines in the same places are other lines.
    const bool haveSameKeys = std::ranges::equal(lines, _lines, {}, &Line::key, &Line::key);
    _lines = std::move(lines);

    if (!_lines.empty())
    {
        _heads->SetClass("signed", _lines.front().sign.has_value());
    }

    if (!haveSameKeys)
    {
        _shown.clear();
        _area.setLines(0, LINE_HEIGHT);
    }

    list(found(), picks);
}

void PickList::search(const std::string& typed)
{
    _typed = typed;
    std::vector<size_t> shown = found();
    // What was typed finds a line to take with Enter.
    const std::vector<size_t> picks =
        isSearching() && !shown.empty() ? std::vector<size_t>{_lines[shown.front()].key} : std::vector<size_t>();
    list(std::move(shown), picks);

    // Also where the lines are those of before: Enter takes only a line that's seen.
    if (_last.has_value())
    {
        _toShow = placeOf(*_last);
    }
}

void PickList::setTexts(size_t key, std::vector<CString> texts)
{
    if (const auto line = std::ranges::find(_lines, key, &Line::key); line != _lines.end())
    {
        line->texts = std::move(texts);
        _area.refresh();
    }
}

void PickList::setTick(size_t key, bool isTicked)
{
    if (const auto line = std::ranges::find(_lines, key, &Line::key); line != _lines.end())
    {
        line->tick = isTicked;
        _area.refresh();
    }
}

std::optional<size_t> PickList::placeOf(size_t key) const
{
    const auto at = std::ranges::find_if(_shown, [&](size_t line) { return _lines[line].key == key; });
    return at != _shown.end() ? std::optional(static_cast<size_t>(at - _shown.begin())) : std::nullopt;
}

std::optional<size_t> PickList::picked() const
{
    const std::vector<size_t> all = allPicked();
    return all.empty() ? std::nullopt : std::optional(all.front());
}

std::vector<size_t> PickList::allPicked() const
{
    std::vector<size_t> keys;

    for (const size_t line : _shown)
    {
        if (isPicked(_lines[line].key))
        {
            keys.push_back(_lines[line].key);
        }
    }

    return keys;
}

void PickList::pick(size_t key)
{
    if (const std::optional<size_t> at = placeOf(key); at.has_value())
    {
        pickAt(*at, false, false);
        _toShow = at;
    }
}

void PickList::pickNone()
{
    _picks.clear();
    _first.reset();
    _last.reset();
    _area.refresh();
}

void PickList::pickLastIfNone()
{
    if (!_shown.empty() && _picks.empty())
    {
        pick(shownLine(_shown.size() - 1).key);
    }
}

bool PickList::pickAt(size_t at, bool isAdded, bool isRange)
{
    const std::vector<size_t> before = allPicked();
    const size_t key = shownLine(at).key;
    const std::optional<size_t> first = _first.has_value() ? placeOf(*_first) : std::nullopt;

    if (_picksMany && isRange && first.has_value())
    {
        _picks.clear();

        for (size_t i = (std::min)(*first, at); i <= (std::max)(*first, at); i++)
        {
            _picks.push_back(shownLine(i).key);
        }
    }
    else if (_picksMany && isAdded)
    {
        isPicked(key) ? static_cast<void>(std::erase(_picks, key)) : _picks.push_back(key);
        _first = key;
    }
    else
    {
        _picks = {key};
        _first = key;
    }

    _last = key;
    _area.refresh();
    return allPicked() != before;
}

bool PickList::act(const UiAct& act)
{
    if (act.name != _act || act.kind != Rml::EventId::Mousedown)
    {
        return false;
    }

    const std::optional<size_t> at = wholeNumberOf<size_t>(act.value);
    return at.has_value() && *at < _shown.size() && pickAt(*at, isAddHeld(), isShiftHeld());
}

bool PickList::isDoubleClick(const UiAct& act) const
{
    return act.name == _act && act.kind == Rml::EventId::Dblclick;
}

std::optional<size_t> PickList::tickOf(const UiAct& act) const
{
    const bool isTick = act.kind == Rml::EventId::Mousedown && act.name.size() == _act.size() + TICK_ACT.size() &&
                        act.name.starts_with(_act) && act.name.ends_with(TICK_ACT);
    return isTick ? wholeNumberOf<size_t>(act.value) : std::nullopt;
}

bool PickList::key(SDL_Keycode key)
{
    if (key != SDLK_UP && key != SDLK_DOWN)
    {
        return false;
    }

    const std::optional<size_t> last = _last.has_value() ? placeOf(*_last) : std::nullopt;

    if (const std::optional<size_t> at = pickedByKey(key, last, _shown.size()); at.has_value())
    {
        pickAt(*at, false, isShiftHeld());
        _toShow = at;
    }

    return true;
}

bool PickList::hasKeys() const
{
    return _list->GetContext()->GetFocusElement() == _list;
}

void PickList::takeKeys()
{
    _list->Focus();
}

void PickList::update()
{
    if (_toShow.has_value() && *_toShow < _area.count())
    {
        _area.show(*_toShow);
    }

    _toShow.reset();
    _area.update();

    // The headings stay over their columns when the scroll bar takes some of the width.
    if (const float width = _area.width(); width != _headsWidth)
    {
        _headsWidth = width;
        _heads->SetProperty("width", std::format("{}dp", width));
    }
}
