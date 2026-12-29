#include "stdafx.h"
#include "EditorGuide.h"
#include "update/MCReleaseHosts.h"

#include <algorithm>
#include <cctype>

std::string_view guideHeading(GuideTopic topic)
{
    switch (topic)
    {
        case GuideTopic::Terrain:
            return "Terrain";
        case GuideTopic::Roads:
            return "Roads and Walls";
        case GuideTopic::Buildings:
            return "Buildings";
        case GuideTopic::Units:
            return "Units";
        case GuideTopic::DropZones:
            return "Drop Zones";
        case GuideTopic::Select:
            return "Select";
        case GuideTopic::Ground:
            return "The Ground";
        case GuideTopic::All:
            break;
    }

    return {};
}

std::string guideAddress(GuideTopic topic)
{
    std::string address(MCReleaseHosts::EditorGuide);
    std::string anchor(guideHeading(topic));

    if (anchor.empty())
    {
        return address;
    }

    // As GitHub's page names a heading of letters and spaces.
    std::ranges::transform(anchor, anchor.begin(), [](unsigned char letter)
                           { return letter == ' ' ? '-' : static_cast<char>(std::tolower(letter)); });
    return address + "#" + anchor;
}

std::string guideNotOpenedText(GuideTopic topic)
{
    return "The guide couldn't be opened. It's at " + guideAddress(topic);
}
