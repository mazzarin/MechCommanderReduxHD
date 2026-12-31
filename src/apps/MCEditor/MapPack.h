#pragma once

// Port-only (Redux HD): a finished map written as the package its maker sends (logistics/MCMapPackage.h). What every
// package of a map says of it is kept with the map, in Data\Missions\NAME.package.json, so it's asked once.

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "logistics/MCAddedMaps.h"
#include "logistics/MCMapPackage.h"

class DaoDatabase;
class EditorMap;

/// <summary>What a package is asked to say, in UTF-8.</summary>
struct MapPackAsked
{
    /// <summary>Who made it: several names with commas between.</summary>
    std::string author;
    std::string version;
};

/// <summary>The names in <paramref name="author"/>, with commas between.</summary>
std::vector<std::string> authorsIn(std::string_view author);

/// <summary>The file what's kept with map <paramref name="name"/> for its packages is in.</summary>
CString mapPackPath(const CString& name);

/// <summary>What to propose for map <paramref name="name"/>'s next package: its last one's author, and the version after.</summary>
MapPackAsked nextMapPack(const CString& name);

/// <summary>
/// Why a package of map <paramref name="name"/>, of kind <paramref name="kind"/>, can't say what it's asked, known before
/// it's written; nothing when it can.
/// </summary>
std::optional<std::string> whyNotAsked(MCMapPackage::MCKind kind, const CString& name, const MapPackAsked& asked);

/// <summary>
/// Whether campaign <paramref name="name"/>'s packages say it starts on the expansion's ground, as its first did: a
/// player's saves of it are listed by that. None before the first.
/// </summary>
std::optional<bool> keptExpansion(const CString& name);

/// <summary>
/// Why map <paramref name="name"/>'s files aren't its mission and its ground as they stand, a sentence; nothing when they
/// are. The mission is in its text, or in <paramref name="database"/> for one saved before there were texts; the files of a
/// finished map from elsewhere, which has neither, are taken as they are.
/// </summary>
std::optional<std::string> whyMapNotBuilt(DaoDatabase& database, const CString& name);

/// <summary>The game's folder as the added maps' code takes it: the editor's, with no launcher's or player's.</summary>
MCAddedMaps::MCPlaces editorPlaces();

/// <summary>
/// Writes <paramref name="map"/>, whose files a save wrote as map <paramref name="name"/>'s, to the package
/// <paramref name="to"/>, and keeps what it was asked for the next one.
/// </summary>
/// <returns>The package's list; or why it wasn't written, in sentences in UTF-8.</returns>
std::expected<MCMapPackage::MCList, std::string> packMap(const EditorMap& map, const CString& name,
                                                         const MapPackAsked& asked, const std::filesystem::path& to);

/// <summary>A campaign's package, its missions added one after another, each while it's the map open.</summary>
class CampaignPack
{
public:
    /// <summary>
    /// Adds the files of mission <paramref name="map"/>, which a save wrote as <paramref name="name"/>'s: all of the first
    /// one's, and of a later one's not what its player starts with.
    /// </summary>
    /// <returns>Why it can't be in the package, in UTF-8.</returns>
    std::expected<void, std::string> add(const EditorMap& map, const CString& name, bool isFirst);

    /// <summary>
    /// Writes the package <paramref name="to"/>, and keeps what it was asked for campaign <paramref name="name"/>'s next one;
    /// <paramref name="expansion"/> as MCMapPackage::MCCampaignFacts has it.
    /// </summary>
    std::expected<MCMapPackage::MCList, std::string> write(const MCCampaignSource& campaign, bool expansion,
                                                           const CString& name, const MapPackAsked& asked,
                                                           const std::filesystem::path& to) const;

private:
    std::vector<MCMapPackage::MCMapFile> _files;
    std::vector<std::string> _needs;
};
