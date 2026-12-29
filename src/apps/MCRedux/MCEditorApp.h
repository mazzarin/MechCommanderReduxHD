#pragma once

#include <expected>
#include <filesystem>
#include <string>

/// <summary>
/// Port-only (Redux HD): where the game and the map editor find each other. On a Mac the editor is an app inside the
/// game's (Contents/Helpers), so an update of the game's brings it, under one signature; a link to it beside the game's app
/// is what a player opens.
/// </summary>
namespace MCEditorApp
{
    /// <summary>The editor's program for the game's, <paramref name="game"/>, which is in an app.</summary>
    std::filesystem::path EditorFor(const std::filesystem::path& game);

    /// <summary>
    /// The game's program for the editor's, <paramref name="editor"/> (its real path, not the link's): the one beside it;
    /// else that of the app the editor's own is in; else, for a developer's build in no app, that of the first app beside
    /// it. Where there's none, the one that would be beside it.
    /// </summary>
    std::filesystem::path GameFor(const std::filesystem::path& editor);

    /// <summary>The app <paramref name="app"/> is a helper of, as the editor's is the game's; empty when it's none's.</summary>
    std::filesystem::path HolderOf(const std::filesystem::path& app);

    /// <summary>
    /// Links the editor beside the game's app <paramref name="gameApp"/>, once: a folder that has had the link, by this or
    /// by the installer, is noted in <paramref name="userFolder"/>, and a player who removes the link never gets it again.
    /// What is there by its name, a link or not, stays as it is. Nothing is made for an app without the editor.
    /// </summary>
    /// <returns>Whether it made the link; or what went wrong.</returns>
    std::expected<bool, std::string> LinkBeside(const std::filesystem::path& gameApp,
                                                const std::filesystem::path& userFolder);
}
