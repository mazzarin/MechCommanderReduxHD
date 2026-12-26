#pragma once

// Port-only (Redux HD): whether a path a stranger's file names, an update's list (update/MCContentList.h) or a map's
// package (logistics/MCMapPackage.h), can only be a file in the folder it's meant for, on every system. Only the
// standard library: the map editor builds it (MCEditor.vcxproj).

#include <string>
#include <string_view>

namespace MCSafePath
{
    /// <summary>
    /// What's wrong with relative path <paramref name="path"/>, whose parts <c>/</c> parts, to follow it in a sentence
    /// ("has a \"..\" part"); empty for a safe one. Refused: a root or a drive, <c>..</c>, a part that's empty or ends in
    /// a dot or a space, a character Windows refuses or takes for another file's name, anything outside printable ASCII,
    /// Windows' device names, and over 200 bytes.
    /// </summary>
    std::string Problem(std::string_view path);

    /// <summary>
    /// <paramref name="path"/> as Windows and the Mac compare names: a to z as capitals (a safe path is ASCII), so two
    /// that differ only by case are one.
    /// </summary>
    std::string Folded(std::string_view path);
}
