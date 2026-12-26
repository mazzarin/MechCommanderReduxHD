#pragma once

#include <optional>

class MapDocument;

// Port-only (Redux HD): what File > Write Distribution File does without its boxes: the original's .dpk, for the players of
// the original game (its pieces are DistributionFile.h's). Redux HD's own package is MapPack.h's.

/// <summary>What the kinds of distribution file are called where one is chosen, and the ends of their names.</summary>
inline constexpr char PACKAGE_KIND[] = "Redux HD Maps (*.mcgmap)";
inline constexpr char PACKAGE_EXTENSION[] = ".mcgmap";
inline constexpr char DPK_KIND[] = "MCX Distribution Files, for the original game (*.dpk)";
inline constexpr char DPK_EXTENSION[] = ".dpk";
/// <summary>What a package is asked to say (MapPackAsked).</summary>
inline constexpr char PACKAGE_AUTHOR_LABEL[] = "Made by";
inline constexpr char PACKAGE_VERSION_LABEL[] = "Version";

/// <summary>The mission a distribution file of <paramref name="document"/> is of: its title without folder and extension.</summary>
CString distributionNameOf(const MapDocument& document);

/// <summary>Whether a distribution file called <paramref name="path"/> is to be a .dpk.</summary>
bool isDpkPath(const CString& path);

/// <summary>
/// Why <paramref name="document"/>'s mission <paramref name="name"/> can't be written to the .dpk <paramref name="path"/>,
/// known before it's tried: something in it the original game has no way to get, or a place that can't be written to.
/// </summary>
std::optional<CString> whyNotDpk(MapDocument& document, const CString& name, const CString& path);

/// <summary>
/// Writes <paramref name="document"/>'s mission <paramref name="name"/>, whose files a save wrote, to the .dpk
/// <paramref name="path"/>. The mission's own files stay as they are, and what was there does when it can't be written.
/// </summary>
/// <returns>Whether it was written.</returns>
bool writeDpk(MapDocument& document, CString name, const CString& path);

/// <summary>What is said when <paramref name="path"/> couldn't be written.</summary>
CString distributionNotWritten(const CString& path);
