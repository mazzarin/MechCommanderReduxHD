#pragma once

// By its own folder: the tests read the settings too.
#include "PaneLayout.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Port-only (Redux HD): what the editor's window keeps from one time to the next on the systems without MFC, in one file of
// the player's folder, where Windows' editor has the registry's HKCU\Software\FIT\Dreditor. No Windows or MFC type here.

/// <summary>The window's settings; as they are they're a first start's.</summary>
struct EditorSettings
{
    /// <summary>The file's name in the player's Redux folder.</summary>
    static constexpr std::string_view FILE_NAME = "mapeditor.json";
    /// <summary>The most maps File > Open Recent has, as Windows' editor keeps.</summary>
    static constexpr size_t MOST_RECENT = 4;
    /// <summary>The window's shortest and longest side, in points.</summary>
    static constexpr int32_t SMALLEST_SIDE = 320;
    static constexpr int32_t LARGEST_SIDE = 8192;

    struct Size
    {
        int32_t width = 0;
        int32_t height = 0;

        bool operator==(const Size&) const = default;
    };

    /// <summary>The window's size in points, and whether it filled the screen.</summary>
    std::optional<Size> size;
    bool isMaximized = false;
    /// <summary>The theme chosen; none while it's the system's.</summary>
    std::optional<bool> isDark;
    /// <summary>Whether each pane and bar is shown, by its element.</summary>
    std::map<std::string, bool> panes;
    /// <summary>Where the panes are, shown or not.</summary>
    PaneLayout layout;
    /// <summary>The maps last opened and saved, their .fit files, the last first.</summary>
    std::vector<std::filesystem::path> recentMaps;
    /// <summary>The folder the last distribution file was written to.</summary>
    std::filesystem::path distributionFolder;

    bool operator==(const EditorSettings&) const = default;

    /// <summary>Whether a window's side can be <paramref name="side"/> points.</summary>
    static bool isSide(int64_t side) { return side >= SMALLEST_SIDE && side <= LARGEST_SIDE; }
    /// <summary>
    /// What <paramref name="file"/> keeps: a first start's where there is none, and for what in it isn't as it must be,
    /// which the log says.
    /// </summary>
    static EditorSettings read(const std::filesystem::path& file);
    /// <summary>Writes them to <paramref name="file"/>, whole or not at all.</summary>
    /// <returns>Why they couldn't be.</returns>
    std::expected<void, std::string> write(const std::filesystem::path& file) const;

    /// <summary>Puts <paramref name="map"/> first among the recent maps.</summary>
    void addRecent(const std::filesystem::path& map);
};
