#pragma once

// Only standard headers: the app's MCGameFolder.cpp, built without MCCore's precompiled header, includes this too.
#include <filesystem>
#include <string>
#include <string_view>

/// <summary>
/// A path held in a string is UTF-8 on every platform: game paths (the retail data's are ASCII), SDL's paths and the
/// command line's. These convert between those and std::filesystem::path; path::string and a path built from a
/// std::string use the ANSI code page on Windows, and string throws on a name the code page can't spell.
/// </summary>
namespace MCFileSystem
{
    /// <summary>The UTF-8 spelling of <paramref name="path"/>.</summary>
    inline std::string ToUtf8(const std::filesystem::path& path)
    {
        const std::u8string text = path.u8string();
        return std::string(text.begin(), text.end());
    }

    /// <summary>
    /// Port-only: <paramref name="text"/> as UTF-8: its UTF-8 characters as they stand, and each other byte read as the
    /// Windows-1252 character it is in 1998's files (a fan map's mission, a briefing).
    /// </summary>
    std::string MendUtf8(std::string_view text);

    /// <summary>Port-only: the UTF-8 <paramref name="text"/> cut to <paramref name="most"/> bytes where a character starts.</summary>
    std::string_view WholeCharacters(std::string_view text, size_t most);

    /// <summary>
    /// The path that the UTF-8 string <paramref name="text"/> spells, mended first (<see cref="MendUtf8"/>): a name from a
    /// map or another machine may not be UTF-8, and Windows' library throws on one that isn't.
    /// </summary>
    std::filesystem::path FromUtf8(std::string_view text);
}
