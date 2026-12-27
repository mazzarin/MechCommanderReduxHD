#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// Port-only (Redux HD): the pages Help opens, the parts of the editor's guide (EDITOR.md at the repository's root) on the
// web, in place of 1998's help file, which Windows hasn't shown since Windows 7.

/// <summary>What Help is asked about.</summary>
enum class GuideTopic : uint8_t
{
    /// <summary>The guide from its start.</summary>
    All,
    Terrain,
    Roads,
    Buildings,
    Units,
    DropZones,
    Select,
    Ground,
};

/// <summary>The heading of the part that tells of <paramref name="topic"/>; empty for the guide from its start.</summary>
std::string_view guideHeading(GuideTopic topic);
/// <summary>The web page of <paramref name="topic"/>.</summary>
std::string guideAddress(GuideTopic topic);
/// <summary>What to say when no browser shows that page.</summary>
std::string guideNotOpenedText(GuideTopic topic);
