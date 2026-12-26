#pragma once

// Port-only (Redux HD): the files an ABL script includes, read off its text without compiling it: a match's data compares
// them with the script (network/MCGameDataHash.h), and a map's package takes them along (logistics/MCAddedMaps.h). Only
// the standard library: the map editor builds it (MCEditor.vcxproj).

#include <string>
#include <string_view>
#include <vector>

/// <summary>
/// The files ABL source <paramref name="text"/> includes, as MCAblScanner opens them: <c>#include "file"</c> as written,
/// <c>#include_ "file"</c> in <paramref name="moduleFolder"/> (the folder of the module's own file, the one compiled,
/// whatever file includes it), which ends in its slash. Comments are skipped.
/// </summary>
std::vector<std::string> MCAblIncludes(std::string_view text, std::string_view moduleFolder);
