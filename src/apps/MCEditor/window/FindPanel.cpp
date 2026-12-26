#include "stdafx.h"
#include "window/FindPanel.h"
#include "EditorText.h"
#include "window/MapPanel.h"

#include <RmlUi/Core/Elements/ElementFormControlInput.h>

namespace
{
    // The bar's elements, whose acts have their names.
    constexpr char BAR[] = "find";
    constexpr char TEXT[] = "find-text";
    constexpr char COUNT[] = "find-count";
    constexpr char PREVIOUS[] = "find-previous";
    constexpr char NEXT[] = "find-next";
    constexpr char CLOSE[] = "find-close";
    constexpr char HIDDEN[] = "hidden";
    constexpr char OFF[] = "off";
}

Rml::Element& FindPanel::find(const char* id) const
{
    return *_document.GetElementById(id);
}

void FindPanel::open(MapPanel& map, MapDocument& document)
{
    const bool isOpen = _map.has_value();
    auto* text = rmlui_dynamic_cast<Rml::ElementFormControlInput*>(&find(TEXT));

    if (!isOpen)
    {
        _map = map;
        _model.open(map, document);
        find(BAR).SetClass(HIDDEN, false);
        // An element that isn't laid out takes no keys.
        _document.UpdateDocument();
    }

    text->Focus();
    text->Select();

    if (!isOpen)
    {
        _model.look(shownText(text->GetValue()));
        redraw();
    }
}

void FindPanel::close()
{
    if (!_map.has_value())
    {
        return;
    }

    if (isFocused())
    {
        _document.Focus();
    }

    find(BAR).SetClass(HIDDEN, true);
    _model.close();
    redraw();
    _map.reset();
}

bool FindPanel::isFocused() const
{
    return _map.has_value() && _document.GetContext()->GetFocusElement() == &find(TEXT);
}

bool FindPanel::act(const UiAct& act)
{
    if (!_map.has_value())
    {
        return false;
    }

    if (act.name == TEXT && act.kind == Rml::EventId::Change)
    {
        _model.look(shownText(act.typed));
        redraw();
        return true;
    }

    const bool isButton = act.name == PREVIOUS || act.name == NEXT || act.name == CLOSE;

    if (!isButton || act.kind != Rml::EventId::Click)
    {
        return isButton;
    }

    if (act.name == CLOSE)
    {
        close();
    }
    else
    {
        step(act.name == NEXT ? 1 : -1);
    }

    return true;
}

bool FindPanel::key(SDL_Keycode key, bool withShift)
{
    switch (key)
    {
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        {
            step(withShift ? -1 : 1);
            return true;
        }
        case SDLK_UP:
        {
            step(-1);
            return true;
        }
        case SDLK_DOWN:
        {
            step(1);
            return true;
        }
        case SDLK_ESCAPE:
        {
            close();
            return true;
        }
        case SDLK_TAB:
        {
            _document.Focus();
            return true;
        }
        default:
            return false;
    }
}

void FindPanel::step(int32_t delta)
{
    _model.step(delta);
    redraw();
}

void FindPanel::redraw() const
{
    _map->get().drawAgain();
}

void FindPanel::drawMarks(const POINT& origin, HDC dc, const SIZE& size, int32_t zoom)
{
    _model.update();
    _model.drawMarks(origin, dc, size, zoom);
}

void FindPanel::update()
{
    if (!_map.has_value())
    {
        return;
    }

    if (const std::string count = uiText(_model.countText()); find(COUNT).GetInnerRML() != count)
    {
        find(COUNT).SetInnerRML(count);
    }

    find(PREVIOUS).SetClass(OFF, !_model.hasFound());
    find(NEXT).SetClass(OFF, !_model.hasFound());
}
