#include "stdafx.h"
#include "NewMapModel.h"
#include "EditorText.h"
#include "ObjectLibrary.h"
#include "resource.h"

#include <algorithm>

namespace
{
    /// <summary>What the Cermak names' string ids add to Port Arthur's (IDS_ASH for IDS_DIRT, IDS_SAND for IDS_GRASS).</summary>
    constexpr UINT CERMAK_STRING_OFFSET = IDS_ASH - IDS_DIRT;
}

void NewMapModel::setCoverage(Cover cover, int32_t percent)
{
    of(cover) = std::clamp(percent, 0, MAX_COVERAGE);

    if (cover == Cover::Water)
    {
        const int32_t rest = MAX_COVERAGE - coverage(Cover::Water);
        of(Cover::Forest) = (std::min)(coverage(Cover::Forest), rest);
        of(Cover::Hills) = (std::min)(coverage(Cover::Hills), rest);
    }
    else
    {
        of(Cover::Water) = (std::min)(coverage(Cover::Water), MAX_COVERAGE - coverage(cover));
    }
}

CString NewMapModel::groundName(int32_t which) const
{
    return resourceText((which == 0 ? IDS_GRASS : IDS_DIRT) + (locale != 0 ? CERMAK_STRING_OFFSET : 0));
}

NewMapSettings NewMapModel::accept() const
{
    useTileSet(locale != 0);
    return {.size = size,
            .texture = static_cast<uint8_t>(ground == 0 ? 1 : 0),
            .water = coverage(Cover::Water),
            .forest = coverage(Cover::Forest),
            .hill = coverage(Cover::Hills)};
}
