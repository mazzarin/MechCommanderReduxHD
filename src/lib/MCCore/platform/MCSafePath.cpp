// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "platform/MCSafePath.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>

namespace
{
    constexpr char Separator = '/';
    /// <summary>Characters Windows refuses in a name.</summary>
    constexpr std::string_view WindowsRefuses = "\\:*?\"<>|";
    /// <summary>
    /// Characters that can make a name mean another file on Windows: '~' its short names (PROGRA~1), '$' its system
    /// files and streams ($MFT, $DATA). No game or HD file's name has either.
    /// </summary>
    constexpr std::string_view MeansAnother = "~$";
    /// <summary>The first character that isn't a control character, DEL, and the first byte past ASCII.</summary>
    constexpr unsigned char FirstPrintable = 0x20;
    constexpr unsigned char Delete = 0x7f;
    constexpr unsigned char PastAscii = 0x80;
    /// <summary>
    /// Windows' device names, which a file can't take whatever its extension (nor with spaces or dots before it: "NUL
    /// .txt" is NUL).
    /// </summary>
    constexpr std::array<std::string_view, 6> ReservedNames = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
    constexpr std::array<std::string_view, 2> NumberedReservedNames = {"COM", "LPT"};
    constexpr size_t NumberedReservedLength = 4;
    /// <summary>The longest path a list may name, in bytes (the game folder's own path comes on top).</summary>
    constexpr size_t MaxPathBytes = 200;

    /// <summary>Whether <paramref name="stem"/>, upper-cased, is one of Windows' device names.</summary>
    bool IsDeviceName(const std::string& stem)
    {
        if (std::ranges::find(ReservedNames, stem) != ReservedNames.end())
        {
            return true;
        }

        return stem.size() == NumberedReservedLength &&
               std::ranges::find(NumberedReservedNames, std::string_view(stem).substr(0, 3)) !=
                   NumberedReservedNames.end() &&
               stem[3] >= '0' && stem[3] <= '9';
    }

    /// <summary>Whether the part <paramref name="part"/> is one of Windows' device names, with or without an extension.</summary>
    bool IsReservedName(std::string_view part)
    {
        std::string_view stem = part.substr(0, part.find('.'));

        while (!stem.empty() && (stem.back() == ' ' || stem.back() == '.'))
        {
            stem.remove_suffix(1);
        }

        return IsDeviceName(MCSafePath::Folded(stem));
    }
}

std::string MCSafePath::Folded(std::string_view path)
{
    std::string folded(path);

    for (char& c : folded)
    {
        if (c >= 'a' && c <= 'z')
        {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }

    return folded;
}

std::string MCSafePath::Problem(std::string_view path)
{
    if (path.empty())
    {
        return "is empty";
    }

    if (path.size() > MaxPathBytes)
    {
        return std::format("is longer than {} bytes", MaxPathBytes);
    }

    if (path.front() == Separator)
    {
        return "starts at the disk's root";
    }

    for (const char c : path)
    {
        const auto byte = static_cast<unsigned char>(c);

        if (byte < FirstPrintable || byte == Delete)
        {
            return "holds a control character";
        }

        // Only ASCII: the systems spell other letters in more ways than one, so two names could be one file.
        if (byte >= PastAscii)
        {
            return "holds a letter outside ASCII";
        }

        if (WindowsRefuses.contains(c))
        {
            return std::format("holds '{}', which Windows refuses in a name", c);
        }

        if (MeansAnother.contains(c))
        {
            return std::format("holds '{}', which can make a name mean another file on Windows", c);
        }
    }

    size_t start = 0;

    while (start <= path.size())
    {
        const size_t end = (std::min)(path.find(Separator, start), path.size());
        const std::string_view part = path.substr(start, end - start);

        if (part.empty())
        {
            return "has an empty part";
        }

        if (part == "." || part == "..")
        {
            return std::format("has a \"{}\" part", part);
        }

        if (part.back() == '.' || part.back() == ' ')
        {
            return "has a part ending in a dot or space, which Windows drops";
        }

        if (IsReservedName(part))
        {
            return std::format("has \"{}\", a name Windows keeps for a device", part);
        }

        start = end + 1;
    }

    return {};
}
