// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "abl/MCAblIncludes.h"

#include <algorithm>

std::vector<std::string> MCAblIncludes(std::string_view text, std::string_view moduleFolder)
{
    constexpr std::string_view LineComment = "//";
    constexpr std::string_view BlockCommentStart = "/*";
    constexpr std::string_view BlockCommentEnd = "*/";
    constexpr std::string_view Spaces = " \t";
    constexpr std::string_view WordEnds = " \t\r\n";
    std::vector<std::string> files;
    size_t at = 0;

    while (at < text.size())
    {
        const std::string_view rest = text.substr(at);

        if (rest.starts_with(LineComment))
        {
            at = text.find('\n', at);
            continue;
        }

        if (rest.starts_with(BlockCommentStart))
        {
            const size_t end = text.find(BlockCommentEnd, at + BlockCommentStart.size());
            at = end == std::string_view::npos ? end : end + BlockCommentEnd.size();
            continue;
        }

        if (rest.front() != '#')
        {
            at++;
            continue;
        }

        const size_t wordEnd = std::min(text.find_first_of(WordEnds, at + 1), text.size());
        const std::string_view directive = text.substr(at + 1, wordEnd - at - 1);
        at = wordEnd;

        if (directive != "include" && directive != "include_")
        {
            continue;
        }

        const size_t open = text.find_first_not_of(Spaces, at);

        if (open == std::string_view::npos || text[open] != '"')
        {
            continue;
        }

        const size_t close = text.find('"', open + 1);

        if (close == std::string_view::npos)
        {
            break;
        }

        const std::string_view name = text.substr(open + 1, close - open - 1);
        files.push_back(directive == "include_" ? std::string(moduleFolder) + std::string(name) : std::string(name));
        at = close + 1;
    }

    return files;
}
