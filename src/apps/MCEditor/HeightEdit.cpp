#include "stdafx.h"
#include "HeightEdit.h"
#include "EditorAction.h"
#include "EditorMap.h"
#include "TileLibrary.h"
#include "TypedNumber.h"
#include "UndoList.h"

namespace
{
    /// <summary>The highest height the box takes.</summary>
    constexpr int32_t MAX_HEIGHT = 0x80;
    /// <summary>The tool's step, which setting a height doesn't use.</summary>
    constexpr int32_t RAISE_STEP = 1;
}

HeightEdit::HeightEdit(EditorMap& map) : _map(map), _tool(RAISE_STEP, TEXTURE_NONE, true, 0)
{
    _tool.begin(map);
    int32_t sum = 0;
    int32_t count = 0;

    for (const POINT& vertex : map.selectedVertices)
    {
        sum += map.vertexElevation(vertex.x, vertex.y);
        count++;
    }

    _height = sum / count;
}

std::optional<CString> HeightEdit::take(const CString& typed)
{
    const std::expected<int32_t, CString> height = checkedNumber(typed, 0, MAX_HEIGHT);
    _height = height.value_or(_height);
    return height.has_value() ? std::nullopt : std::optional(height.error());
}

bool HeightEdit::apply()
{
    _tool.setSelectedElevation(_map, _height);

    if (!_tool.isRefused)
    {
        return true;
    }

    // The ground is as it was when the box opened; another height can be given.
    static_cast<void>(_tool.end());
    _tool.begin(_map);
    return false;
}

void HeightEdit::keep()
{
    if (EditorAction* action = _tool.end(); action != nullptr)
    {
        undoList->push(action);
    }
}

void HeightEdit::takeBack()
{
    if (EditorAction* action = _tool.end(); action != nullptr)
    {
        action->undo();
        delete action;
    }
}
