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

bool HeightBox::take()
{
    const std::optional<CString> why = _edit.take(text(HEIGHT));

    if (why.has_value())
    {
        refuse(HEIGHT, *why);
    }

    return !why.has_value();
}

bool HeightBox::apply()
{
    const bool isDone = _edit.apply();
    _redraw();
    return isDone;
}

void HeightBox::act(const UiAct& act)
{
    // As Windows' box, which has it from the original: a height it refuses applies the last good one.
    if (isClickOn(act, APPLY))
    {
        take();
        apply();
    }
}

void HeightBox::accept()
{
    if (take() && apply())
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
