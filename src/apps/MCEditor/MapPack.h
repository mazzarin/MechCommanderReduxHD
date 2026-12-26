#pragma once

// Port-only (Redux HD): a finished map written as the package its maker sends (logistics/MCMapPackage.h). What every
// package of a map says of it is kept with the map, in Data\Missions\NAME.package.json, so it's asked once.

#include <expected>
#include <filesystem>
#include <optional>
#include <string>

#include "logistics/MCAddedMaps.h"
#include "logistics/MCMapPackage.h"

class EditorMap;

/// <summary>What a package is asked to say, in UTF-8.</summary>
struct MapPackAsked
{
    /// <summary>Who made it: several names with commas between.</summary>
    std::string author;
    std::string version;
};

/// <summary>The file what's kept with map <paramref name="name"/> for its packages is in.</summary>
CString mapPackPath(const CString& name);

/// <summary>What to propose for map <paramref name="name"/>'s next package: its last one's author, and the version after.</summary>
MapPackAsked nextMapPack(const CString& name);

/// <summary>Why map <paramref name="name"/>'s files aren't its text as it stands, a sentence; nothing when they are.</summary>
std::optional<std::string> whyMapNotBuilt(const CString& name);

/// <summary>The game's folder as the added maps' code takes it: the editor's, with no launcher's or player's.</summary>
MCAddedMaps::MCPlaces editorPlaces();

/// <summary>
/// Writes <paramref name="map"/>, whose files a save wrote as map <paramref name="name"/>'s, to the package
/// <paramref name="to"/>, and keeps what it was asked for the next one.
/// </summary>
/// <returns>The package's list; or why it wasn't written, in sentences in UTF-8.</returns>
std::expected<MCMapPackage::MCList, std::string> packMap(const EditorMap& map, const CString& name,
                                                         const MapPackAsked& asked, const std::filesystem::path& to);
