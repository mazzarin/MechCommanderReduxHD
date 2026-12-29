#pragma once

#include <filesystem>
#include <string_view>

/// <summary>
/// Opens the game's map <paramref name="map"/> in the map editor and writes the global map (.gmm) the editor makes of it to
/// <paramref name="path"/>. A header of its own, as the editor's and the game's have classes of the same names. Not on
/// Windows, whose tests have no editor.
/// </summary>
void WriteEditorGlobalMap(std::string_view map, const std::filesystem::path& path);
