#include "stdafx.h"
#include "mission/MCScriptPlace.h"

#include <algorithm>
#include <utility>

namespace
{
    constexpr size_t SpacesALevel = 4;
}

void MCScriptText::Line(int32_t level, std::string_view text)
{
    if (!text.empty())
    {
        _text.append(static_cast<size_t>(level) * SpacesALevel, ' ');
        _text += text;
    }

    _text += '\n';
}

std::string MCInScriptComment(std::string name)
{
    std::ranges::replace_if(name, [](char letter) { return static_cast<uint8_t>(letter) < ' '; }, ' ');
    return name;
}
