#include "stdafx.h"
#include "window/HeightBox.h"

#include <format>

namespace
{
    // The box's elements.
    constexpr char HEIGHT[] = "height";
    constexpr char APPLY[] = "apply";
}

void HeightBox::fill()
{
    put(HEIGHT, std::format("{}", _edit.height()).c_str());
    takeKeys(HEIGHT);
}

bool HeightBox::apply()
{
    const std::expected<bool, CString> isDone = _edit.apply(text(HEIGHT));
    _redraw();

    if (!isDone.has_value())
    {
        refuse(HEIGHT, isDone.error());
    }

    return isDone.value_or(false);
}

void HeightBox::act(const UiAct& act)
{
    if (isClickOn(act, APPLY))
    {
        apply();
    }
}

void HeightBox::accept()
{
    if (apply())
    {
        _edit.keep();
        end(true);
    }
}

void HeightBox::cancel()
{
    _edit.takeBack();
    _redraw();
    end(false);
}
