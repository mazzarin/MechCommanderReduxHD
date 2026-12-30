#pragma once

// Port-only (Redux HD): a game folder for the tests of the map editor's core (src/cmake/editor.cmake's mc_editor). The
// core's stdafx.h comes first, so a test that includes this is built without the tests' precompiled header, with
// MC_EDITOR_PORTABLE, and no part of the Windows projects' tests (as EditorMapTests.cpp is).

#include "../../MCEditor/stdafx.h"

#include "../../MCEditor/EditorFiles.h"
#include "../../MCEditor/EditorPath.h"
#include "../../MCEditor/GameFiles.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "MCCore.h"
#include "MCScratchFolder.h"
#include "MCTest.h"
#include "TestGame.h"
#include "lib/MCFile.h"
#include "platform/MCFileSystem.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

/// <summary>A file of the game's, loose or in an archive; empty when there is none.</summary>
inline std::string TextOf(const GameFiles& files, std::string_view path)
{
    const std::optional<std::vector<uint8_t>> bytes = files.read(path);
    return bytes.has_value() ? std::string(bytes->begin(), bytes->end()) : std::string();
}

/// <summary>
/// A game folder of a test's own, which the editor may write in: the game's art and archives linked, the editor's folder
/// copied (it writes its database there). The documents made while it is there work in it.
/// </summary>
class MCEditorTestGame
{
public:
    /// <summary>
    /// Makes the folder, under the tests' scratch folder <paramref name="name"/>, once <see cref="HasEditor"/> has said
    /// there is a game to make it from.
    /// </summary>
    explicit MCEditorTestGame(std::string_view name) : _Folder("mc_editor", name)
    {
        const std::filesystem::path game = MCFileSystem::GameRoot();
        const std::filesystem::path& folder = _Folder.Path();
        std::filesystem::create_directories(TerrainFolder());
        std::filesystem::create_directories(SavesFolder());

        for (const char* art : {"tiles", "sprites", "objects"})
        {
            std::filesystem::create_directory_symlink(Found(game / "data" / art), DataFolder() / art);
        }

        std::filesystem::create_symlink(Found(game / "MISC.FST"), folder / "MISC.FST");
        std::filesystem::copy_file(Found(game / "system.cfg"), folder / "system.cfg");
        std::filesystem::copy(Found(game / EditorFolderName), folder / EditorFolderName);
        SetEditorDataPath(folder.c_str());
        // Another test's messages aren't this one's, nor is the terrain set of the last map it opened.
        static_cast<void>(takeEditorMessages());
        useTileSet(false);
    }

    /// <summary>Whether the game folder has the editor's own files, without which these tests have nothing to do.</summary>
    static bool HasEditor()
    {
        return MCTestGame::Available() &&
               std::filesystem::exists(Found(MCFileSystem::GameRoot() / EditorFolderName / DatabaseName));
    }

    /// <summary>What the editor said since it was last asked, a line a message.</summary>
    static std::string Said()
    {
        std::string said;

        for (const EditorMessage& message : takeEditorMessages())
        {
            said += std::format("{}\n", message.text.GetString());
        }

        return said;
    }

    std::filesystem::path DataFolder() const { return _Folder.Path() / "Data"; }
    std::filesystem::path TerrainFolder() const { return DataFolder() / "Terrain"; }
    /// <summary>
    /// The folder of rooms and saves, there from the start: Linux's disks tell its spellings apart, and the editor, which
    /// has several, takes the one that's there.
    /// </summary>
    std::filesystem::path SavesFolder() const { return DataFolder() / "SaveGame"; }
    /// <summary>
    /// <paramref name="file"/> as the disk spells it, whatever its case: the editor writes yard.FIT, and Linux's disks have
    /// no yard.fit then.
    /// </summary>
    static std::filesystem::path Found(const std::filesystem::path& file) { return filePath(CString(file.c_str())); }

    /// <summary>The editor's database of missions.</summary>
    std::filesystem::path DatabasePath() const { return _Folder.Path() / EditorFolderName / DatabaseName; }

    /// <summary>The path a document opens map <paramref name="name"/> by, or saves it to.</summary>
    CString MapPath(std::string_view name) const
    {
        return CString((TerrainFolder() / std::format("{}{}", name, OpenedExtensions[0])).c_str());
    }

    /// <summary>The file of mission <paramref name="name"/>'s text.</summary>
    std::filesystem::path TextPath(std::string_view name) const
    {
        return DataFolder() / MissionsName / std::format("{}.mission.json", name);
    }

    /// <summary>Gives the folder the game's archive of its maps, as an install has it.</summary>
    void TakeMapArchive() const { TakeArchive(MapArchive); }

    /// <summary>Gives the folder the game's archive of its units' and pilots' files.</summary>
    void TakeUnitArchive() const { TakeArchive(UnitArchive); }

    /// <summary>Gives the folder the room files of the game's match maps.</summary>
    void TakeRoomFiles() const
    {
        constexpr std::string_view RoomExtension = ".mpk";

        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(Found(MCFileSystem::GameRoot() / "data" / "savegame")))
        {
            if (Lower(entry.path().extension().string()) == RoomExtension)
            {
                std::filesystem::copy_file(entry.path(), SavesFolder() / entry.path().filename());
            }
        }
    }

    /// <summary>
    /// Gives the folder the rest of the game, so the game plays from it: its files linked, but for the folders the editor
    /// writes in (its saves', for a single-player mission, the missions' and the finished maps'), which are copied.
    /// </summary>
    void TakeWholeGame() const
    {
        constexpr std::string_view Data = "data";
        constexpr std::string_view Saves = "savegame";
        const std::filesystem::path game = MCFileSystem::GameRoot();
        TakeFolder(game / Data / Saves, SavesFolder());
        TakeFolder(game / Data / MissionsName, DataFolder() / MissionsName);
        TakeFolder(game / MapsName, _Folder.Path() / MapsName);
        LinkMissing(game, _Folder.Path());
        LinkMissing(Found(game / Data), DataFolder());
    }

    /// <summary>Puts the game's map <paramref name="name"/> in the folder, out of the game's archives.</summary>
    void TakeStockMap(std::string_view name) const
    {
        MCTestGame::OpenFastFiles();

        for (const std::string_view extension : OpenedExtensions)
        {
            MCFile file;
            REQUIRE_EQ(file.Open(std::format("data\\terrain\\{}{}", name, extension)), 0);
            std::vector<uint8_t> bytes(file.FileSize());
            REQUIRE_EQ(file.Read(bytes), static_cast<int32_t>(bytes.size()));
            std::ofstream out(TerrainFolder() / std::format("{}{}", name, extension), std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            REQUIRE(out.good());
        }
    }

    /// <summary>
    /// Puts the database <paramref name="path"/> (a FitAbl.mdb) in place of the game's, and takes away what the editor
    /// made of the one before. For before a document opens it.
    /// </summary>
    void TakeDatabase(const std::filesystem::path& path) const
    {
        const std::filesystem::path folder = _Folder.Path() / EditorFolderName;
        std::vector<std::filesystem::path> made;

        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(folder))
        {
            // SQLite's own files beside the database are named after it.
            if (Lower(entry.path().filename().string()).starts_with(MadeDatabaseName))
            {
                made.push_back(entry.path());
            }
        }

        for (const std::filesystem::path& file : made)
        {
            std::filesystem::remove(file);
        }

        std::filesystem::copy_file(path, folder / DatabaseName, std::filesystem::copy_options::overwrite_existing);
    }

private:
    static std::string Lower(std::string name)
    {
        std::ranges::transform(name, name.begin(),
                               [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
        return name;
    }

    /// <summary>Copies folder <paramref name="from"/> of the game, spelled in any case, to <paramref name="to"/>, if it's there.</summary>
    static void TakeFolder(const std::filesystem::path& from, const std::filesystem::path& to)
    {
        const std::filesystem::path found = Found(from);

        if (std::filesystem::is_directory(found))
        {
            std::filesystem::copy(found, to, std::filesystem::copy_options::recursive);
        }
    }

    /// <summary>Links in <paramref name="to"/> what <paramref name="from"/> holds and it doesn't, in any case.</summary>
    static void LinkMissing(const std::filesystem::path& from, const std::filesystem::path& to)
    {
        std::set<std::string> there;

        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(to))
        {
            there.insert(Lower(entry.path().filename().string()));
        }

        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(from))
        {
            if (!there.contains(Lower(entry.path().filename().string())))
            {
                std::filesystem::create_symlink(entry.path(), to / entry.path().filename());
            }
        }
    }

    void TakeArchive(std::string_view name) const
    {
        std::filesystem::create_symlink(Found(MCFileSystem::GameRoot() / name), _Folder.Path() / name);
    }

    /// <summary>The editor's folder under the game folder, and its database in it, as they came.</summary>
    static constexpr std::string_view EditorFolderName = "teditor";
    static constexpr std::string_view DatabaseName = "fitabl.mdb";
    /// <summary>The folders of the missions' texts, in the data folder, and of the finished maps, in the game's.</summary>
    static constexpr std::string_view MissionsName = "Missions";
    static constexpr std::string_view MapsName = "Maps";
    static constexpr std::string_view MapArchive = "TERRAIN.FST";
    static constexpr std::string_view UnitArchive = "MISSION.FST";
    /// <summary>The database the editor makes of it (DaoDatabase::Open).</summary>
    static constexpr std::string_view MadeDatabaseName = "fitabl.db";
    /// <summary>The files the editor opens a map from: its settings, which it is opened by, its ground and its objects.</summary>
    static constexpr std::string_view OpenedExtensions[] = {".fit", ".elv", ".obj"};

    MCScratchFolder _Folder;
};
