#include "MCSteamVariables.h"

#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>
#include <algorithm>
#include <cstdlib>

namespace
{
    constexpr const char* PreloadVariable = "LD_PRELOAD";
    constexpr const char* LibrariesVariable = "LD_LIBRARY_PATH";
    /// <summary>Steam's word for the folder its own libraries are in (steam-runtime's run.sh).</summary>
    constexpr const char* RuntimeVariable = "STEAM_RUNTIME";
    /// <summary>The overlay's file, one for each of a PC's two kinds of program.</summary>
    constexpr std::string_view Overlay = "gameoverlayrenderer.so";
    /// <summary>What the system takes between two of a list.</summary>
    constexpr std::string_view PreloadedBreaks = ": ";
    constexpr std::string_view FolderBreaks = ":;";

    /// <summary>
    /// <paramref name="list"/> without what <paramref name="goes"/> says; as it was, where that's nothing. An empty
    /// name (Steam's lists begin with one) goes with the rest.
    /// </summary>
    template <typename Goes> std::string Without(std::string_view list, std::string_view breaks, Goes&& goes)
    {
        std::string kept;
        bool any = false;

        for (size_t at = 0; at <= list.size();)
        {
            const size_t end = std::min(list.find_first_of(breaks, at), list.size());
            const std::string_view one = list.substr(at, end - at);
            at = end + 1;

            if (goes(one))
            {
                any = true;
            }
            else if (!one.empty())
            {
                kept += kept.empty() ? "" : ":";
                kept += one;
            }
        }

        return any ? kept : std::string(list);
    }

    /// <summary>What <see cref="MCSteamVariables::TakenOut"/> tells; written only as the process begins.</summary>
    std::vector<std::pair<std::string, std::string>>& Before()
    {
        static std::vector<std::pair<std::string, std::string>> before;
        return before;
    }

    /// <summary><paramref name="name"/> is <paramref name="now"/> from here on, unless it already is.</summary>
    void Take(const char* name, std::string_view before, const std::string& now)
    {
        if (before == now)
        {
            return;
        }

        std::string kept(before);

        // SDL's own copy of the variables too, if it has one by now: zenity is given that.
        if ((now.empty() ? SDL_unsetenv_unsafe(name) : SDL_setenv_unsafe(name, now.c_str(), 1)) != 0)
        {
            SDL_Log("Steam's %s stays for the programs the game opens", name);
            return;
        }

        Before().emplace_back(name, std::move(kept));
    }
}

std::string MCSteamVariables::WithoutOverlay(std::string_view preloaded)
{
    return Without(preloaded, PreloadedBreaks,
                   [](std::string_view library) { return library.substr(library.rfind('/') + 1) == Overlay; });
}

std::string MCSteamVariables::WithoutRuntime(std::string_view folders, std::string_view runtime)
{
    while (runtime.ends_with('/'))
    {
        runtime.remove_suffix(1);
    }

    // Not a folder's path: a player turns the libraries off with STEAM_RUNTIME=0.
    if (!runtime.starts_with('/'))
    {
        return std::string(folders);
    }

    return Without(
        folders, FolderBreaks, [runtime](std::string_view folder)
        { return folder.starts_with(runtime) && (folder.size() == runtime.size() || folder[runtime.size()] == '/'); });
}

void MCSteamVariables::TakeOut()
{
    if (const char* const preloaded = std::getenv(PreloadVariable); preloaded != nullptr)
    {
        Take(PreloadVariable, preloaded, WithoutOverlay(preloaded));
    }

    const char* const folders = std::getenv(LibrariesVariable);

    if (const char* const runtime = std::getenv(RuntimeVariable); folders != nullptr && runtime != nullptr)
    {
        Take(LibrariesVariable, folders, WithoutRuntime(folders, runtime));
    }
}

const std::vector<std::pair<std::string, std::string>>& MCSteamVariables::TakenOut()
{
    return Before();
}
