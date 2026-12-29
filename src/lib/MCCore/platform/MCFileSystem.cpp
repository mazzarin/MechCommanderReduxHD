#include "stdafx.h"
#include "platform/MCFileSystem.h"
#include "lib/MCFilesAhead.h"
#include "main/MCGameContext.h"
#include "platform/MCInput.h"
#if !defined(_WIN32)
#include <climits>
#include <sys/resource.h>
#endif

namespace
{
    /// <summary>The folder that keeps the player's own settings when it isn't the user folder (SetSettingsRoot).</summary>
    std::filesystem::path& SettingsFolder()
    {
        static std::filesystem::path folder;
        return folder;
    }

    /// <summary><paramref name="c"/>'s byte, its ASCII letter upper-cased (no locale's: the same everywhere).</summary>
    unsigned char AsciiUpper(char c)
    {
        const auto byte = static_cast<unsigned char>(c);
        return byte >= 'a' && byte <= 'z' ? static_cast<unsigned char>(byte - 'a' + 'A') : byte;
    }

    /// <summary>A file MCFileSystem::PutImage put: its maker, then (once opened) what it made.</summary>
    struct MCPutImage
    {
        MCFileSystem::MCImageMaker Make;
        std::optional<std::optional<std::vector<uint8_t>>> Made;
    };

    /// <summary>The files PutImage put, by their key (PutKey), and whether there are any (MCFile::Open asks often).</summary>
    struct MCPutImages
    {
        std::mutex Lock;
        std::map<std::string, MCPutImage> Files;
        std::atomic<bool> Any = false;
    };

    MCPutImages& PutImages()
    {
        static MCPutImages images;
        return images;
    }

    /// <summary>A game path as the put files are keyed: upper-cased, its slashes backslashes.</summary>
    std::string PutKey(std::string_view gamePath)
    {
        std::string key;
        key.reserve(gamePath.size());

        for (const char c : gamePath)
        {
            key.push_back(c == '/' ? '\\' : static_cast<char>(AsciiUpper(c)));
        }

        return key;
    }

    /// <summary><paramref name="c"/>'s byte, so names compare as unsigned bytes (UTF-8 after ASCII).</summary>
    unsigned char Byte(char c)
    {
        return static_cast<unsigned char>(c);
    }

    std::vector<std::string> SplitGamePath(std::string_view path)
    {
        std::vector<std::string> parts;
        std::string current;

        for (char c : path)
        {
            if (c == '\\' || c == '/')
            {
                if (!current.empty())
                {
                    parts.push_back(std::move(current));
                }

                current.clear();
            }
            else
            {
                current.push_back(c);
            }
        }

        if (!current.empty())
        {
            parts.push_back(std::move(current));
        }

        return parts;
    }

    bool IsAbsoluteGamePath(std::string_view path)
    {
        if (path.size() >= 2 && path[1] == ':')
        {
            return true;
        }

        return !path.empty() && (path[0] == '\\' || path[0] == '/');
    }

    /// <summary>
    /// Whether <paramref name="part"/> names a drive ("C:"), told by its spelling rather than has_root_name, which only
    /// knows drives on Windows: elsewhere the part would become a folder of that name.
    /// </summary>
    bool IsDrivePart(std::string_view part)
    {
        return part.size() >= 2 && part[1] == ':' && std::isalpha(static_cast<unsigned char>(part[0]));
    }

    /// <summary>
    /// Port-only: the names in each folder the case-blind walk (<see cref="ResolveFrom"/>) looked in, by name lower-cased,
    /// each listing with the folder's time of last change as read: read again only once the folder changes (a name
    /// added, removed or renamed changes it). Reading a folder was most of a lookup's cost: an archive's file isn't
    /// there loose, so each open read the folders on its path in the user folder and the install, the read-ahead's
    /// threads many at once (on the way back from a mission, 23 Nov: 2.4 s of a 39 s recording in opening folders, the
    /// game's thread waiting for the read-ahead; menus-flow's HISTORY entry). A volume whose times are coarse (FAT's two
    /// seconds) could hide a name added in the same tick as a read, but such volumes ignore case, so their names are
    /// found as spelled before the walk looks here.
    /// </summary>
    class MCFolderNames
    {
    public:
        /// <summary>
        /// The entry of <paramref name="folder"/> named <paramref name="name"/> without regard to case (the first so
        /// named, as the folder lists them), or nothing when the folder has none or isn't a folder.
        /// </summary>
        std::optional<std::filesystem::path> Find(const std::filesystem::path& folder, std::string_view name)
        {
            std::error_code error;

            if (!std::filesystem::is_directory(folder, error))
            {
                return std::nullopt;
            }

            const std::filesystem::file_time_type changed = std::filesystem::last_write_time(folder, error);

            if (error)
            {
                return std::nullopt;
            }

            const std::lock_guard lock(_Lock);
            MCListing& listing = _Folders[folder.native()];

            if (!listing.Read || listing.Changed != changed)
            {
                listing.ByName.clear();

                for (const auto& entry : std::filesystem::directory_iterator(folder, error))
                {
                    listing.ByName.try_emplace(Lowered(MCFileSystem::ToUtf8(entry.path().filename())), entry.path());
                }

                // A folder that couldn't be read whole is read again at the next lookup.
                listing.Changed = changed;
                listing.Read = !error;

                if (error)
                {
                    SDL_Log("MCFileSystem: couldn't list %s to look for %.*s without regard to case: %s",
                            MCFileSystem::ToUtf8(folder).c_str(), static_cast<int>(name.size()), name.data(),
                            error.message().c_str());
                }
            }

            const auto found = listing.ByName.find(Lowered(name));
            return found != listing.ByName.end() ? std::optional(found->second) : std::nullopt;
        }

    private:
        /// <summary>A folder's names as last read, and the folder's time of last change then.</summary>
        struct MCListing
        {
            bool Read = false;
            std::filesystem::file_time_type Changed;
            std::unordered_map<std::string, std::filesystem::path> ByName;
        };

        /// <summary><paramref name="name"/> lower-cased as <c>MCPort::StrICmp</c> compares names.</summary>
        static std::string Lowered(std::string_view name)
        {
            std::string lowered(name);
            std::ranges::transform(lowered, lowered.begin(), [](char c)
                                   { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            return lowered;
        }

        /// <summary>The read-ahead's threads look up files with the game's.</summary>
        std::mutex _Lock;
        std::unordered_map<std::filesystem::path::string_type, MCListing> _Folders;
    };

    /// <summary>The folders' names (<see cref="MCFolderNames"/>), shared by every disk source.</summary>
    MCFolderNames& FolderNames()
    {
        static MCFolderNames names;
        return names;
    }

    /// <summary>Resolves <paramref name="gamePath"/> against <paramref name="root"/> (for a relative path).</summary>
    /// <remarks>
    /// A relative path never leaves <paramref name="root"/>: a ".." at the root is ignored, as at a drive's root, and a
    /// part naming a drive ("C:") is skipped, since appending it would replace the path. Paths reach here from saves,
    /// mission data and the network (issue #25).
    ///
    /// A path whose parts are all names is looked for whole first, and taken as spelled when it's there, as the walk
    /// would take it. Windows opens each folder on a path to look in it: walking an HD archive's path folder by folder
    /// opened ~8 folders an archive, each 86 times a minute in a pan, ~1.3 ms of the game's thread an archive (13 Nov).
    /// </remarks>
    std::filesystem::path ResolveFrom(const std::filesystem::path& root, std::string_view gamePath)
    {
        std::filesystem::path result;
        std::vector<std::string> parts = SplitGamePath(gamePath);
        size_t first = 0;
        size_t depth = 0;

        if (IsAbsoluteGamePath(gamePath))
        {
            if (gamePath.size() >= 2 && gamePath[1] == ':')
            {
                result = MCFileSystem::FromUtf8(std::string(gamePath.substr(0, 2)) + "/");
                first = 1;
            }
            else
            {
                result = "/";
            }
        }
        else
        {
            result = root;
        }

        const std::span<const std::string> named = std::span(parts).subspan(first);

        if (std::ranges::none_of(named, [](const std::string& part)
                                 { return part == "." || part == ".." || IsDrivePart(part); }))
        {
            std::filesystem::path whole = result;

            for (const std::string& part : named)
            {
                whole /= MCFileSystem::FromUtf8(part);
            }

            std::error_code error;

            if (std::filesystem::exists(whole, error))
            {
                return whole;
            }
        }

        for (size_t i = first; i < parts.size(); ++i)
        {
            const std::string& part = parts[i];

            if (part == ".")
            {
                continue;
            }

            if (part == "..")
            {
                if (depth > 0)
                {
                    result = result.parent_path();
                    --depth;
                }

                continue;
            }

            // A drive: skipped, not made a folder of that name.
            if (IsDrivePart(part))
            {
                continue;
            }

            ++depth;
            std::filesystem::path exact = result / MCFileSystem::FromUtf8(part);
            std::error_code error;

            if (std::filesystem::exists(exact, error))
            {
                result = std::move(exact);
                continue;
            }

            // Not there as spelled: look for the entry that matches without regard to case.
            if (std::optional<std::filesystem::path> found = FolderNames().Find(result, MCFileSystem::MendUtf8(part)))
            {
                result = std::move(*found);
            }
            else
            {
                result = std::move(exact);
            }
        }

        return result;
    }

    /// <summary>The original's five archives, which a launcher's folder never gives (MCFileSystem::IsLauncherContent).</summary>
    constexpr std::array<std::string_view, 5> BaseArchives = {"ART.FST", "MISC.FST", "MISSION.FST", "SHAPES.FST",
                                                              "TERRAIN.FST"};

    /// <summary>
    /// Port-only (Redux HD's fan campaigns): the player's own files' kind in the folders' root (MCFileSystem::IsPlayersFile),
    /// and the game's own settings of that kind, which a campaign's package gives.
    /// </summary>
    constexpr std::string_view PlayersKind = ".cfg";
    constexpr std::string_view GameSettingsFile = "SYSTEM.CFG";

    /// <summary>
    /// A save's kind (MCSaves' SaveExtension), and a co-op save's (MCCoopCampaign::CopyExtension): in a fan campaign, its own
    /// folder's alone.
    /// </summary>
    constexpr std::string_view SaveKind = ".sav";
    constexpr std::string_view CoopSaveKind = ".coop";

    /// <summary>A launcher's maps' and mods' kinds, and the folder its missions are in.</summary>
    constexpr std::string_view ArchiveKind = ".fst";
    constexpr std::string_view MissionKind = ".mpk";
    constexpr std::array<std::string_view, 2> MissionFolder = {"data", "savegame"};

    /// <summary>Whether <paramref name="name"/> ends with <paramref name="kind"/>, case ignored.</summary>
    bool IsKind(std::string_view name, std::string_view kind)
    {
        return name.size() > kind.size() && MCIEquals(name.substr(name.size() - kind.size()), kind);
    }

    /// <summary>Whether <paramref name="gamePath"/> is the game's settings, SYSTEM.CFG in the game folder's root.</summary>
    bool IsGameSettings(std::string_view gamePath)
    {
        if (IsAbsoluteGamePath(gamePath))
        {
            return false;
        }

        std::vector<std::string> parts = SplitGamePath(gamePath);
        std::erase(parts, ".");
        return parts.size() == 1 && MCIEquals(parts[0], GameSettingsFile);
    }

    /// <summary>The game path of <paramref name="name"/> in the game folder <paramref name="folder"/> (empty: the root).</summary>
    std::string InFolder(std::string_view folder, std::string_view name)
    {
        return folder.empty() ? std::string(name) : std::format("{}\\{}", folder, name);
    }

    /// <summary>
    /// Adds the file <paramref name="name"/> to <paramref name="files"/> as <see cref="AddMatches"/> adds a folder's.
    /// </summary>
    void AddMatch(const std::string& name, const std::string& pattern, std::vector<MCFoundFile>& files,
                  bool MCFoundFile::* found, const std::function<bool(std::string_view)>& wanted = {})
    {
        if (!MCFileSystem::WildcardMatch(pattern, name) || (wanted && !wanted(name)))
        {
            return;
        }

        const auto listed = std::ranges::find_if(files, [&](const MCFoundFile& other)
                                                 { return MCPort::StrICmp(other.Name, name) == 0; });
        MCFoundFile& file = listed != files.end() ? *listed : files.emplace_back(MCFoundFile{.Name = name});
        file.*found = true;
    }

    /// <summary><paramref name="gamePath"/> as <see cref="MCAddedFiles"/> has it.</summary>
    std::string AddedKey(std::string_view gamePath)
    {
        std::string key(gamePath);
        std::ranges::transform(key, key.begin(),
                               [](char c)
                               {
                                   return c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
                               });
        return key;
    }

    /// <summary>
    /// Adds the files in <paramref name="folder"/> that match <paramref name="pattern"/> (and <paramref name="wanted"/>,
    /// when given) to <paramref name="files"/> (once each, case ignored), marked as found by <paramref name="found"/>.
    /// </summary>
    void AddMatches(const std::filesystem::path& folder, const std::string& pattern, std::vector<MCFoundFile>& files,
                    bool MCFoundFile::* found, const std::function<bool(std::string_view)>& wanted = {})
    {
        std::error_code error;

        if (!std::filesystem::is_directory(folder, error))
        {
            return;
        }

        for (const auto& entry : std::filesystem::directory_iterator(folder, error))
        {
            if (!entry.is_regular_file(error))
            {
                continue;
            }

            AddMatch(MCFileSystem::ToUtf8(entry.path().filename()), pattern, files, found, wanted);
        }
    }
}

MCDiskFileSource::MCDiskFileSource() : _Root(std::filesystem::current_path())
{
}

const std::filesystem::path& MCDiskFileSource::OverlayFor(std::string_view gamePath) const
{
    return !_CampaignWriteRoot.empty() && !MCFileSystem::IsPlayersFile(gamePath) ? _CampaignWriteRoot : _UserRoot;
}

bool MCDiskFileSource::HasOverlay(std::string_view gamePath) const
{
    return !OverlayFor(gamePath).empty() && !IsAbsoluteGamePath(gamePath);
}

bool MCDiskFileSource::OverlayOnly(std::string_view gamePath) const
{
    return !_CampaignWriteRoot.empty() && (IsKind(gamePath, SaveKind) || IsKind(gamePath, CoopSaveKind));
}

bool MCDiskFileSource::PackageMayGive(std::string_view gamePath) const
{
    // SYSTEM.CFG is always the install's (SPEC-campaigns.md): the packages' name a CD drive's folders
    // (CDmoviePath "E:\data\movies\"), where a campaign's movies wouldn't be found.
    return !OverlayOnly(gamePath) && !MCFileSystem::IsPlayersFile(gamePath) && !IsGameSettings(gamePath);
}

std::optional<std::filesystem::path> MCDiskFileSource::InCampaignFolder(std::string_view gamePath) const
{
    if (_CampaignRoots.empty() || IsAbsoluteGamePath(gamePath) || !PackageMayGive(gamePath))
    {
        return std::nullopt;
    }

    // The package's, then each package it sits on, top down, as their files lie over one another.
    for (const std::filesystem::path& root : _CampaignRoots)
    {
        std::filesystem::path package = ResolveFrom(root, gamePath);
        std::error_code error;

        if (std::filesystem::is_regular_file(package, error))
        {
            return package;
        }
    }

    return std::nullopt;
}

void MCDiskFileSource::SetGameRoot(const std::filesystem::path& root)
{
    _Root = root;
}

const std::filesystem::path& MCDiskFileSource::GameRoot() const
{
    return _Root;
}

void MCDiskFileSource::SetUserRoot(const std::filesystem::path& root)
{
    _UserRoot = root;

    if (!root.empty())
    {
        std::error_code error;
        std::filesystem::create_directories(root, error);
    }
}

const std::filesystem::path& MCDiskFileSource::UserRoot() const
{
    return _UserRoot.empty() ? _Root : _UserRoot;
}

void MCDiskFileSource::SetLauncherRoot(const std::filesystem::path& root)
{
    _LauncherRoot = root;
}

const std::filesystem::path& MCDiskFileSource::LauncherRoot() const
{
    return _LauncherRoot;
}

void MCDiskFileSource::SetAddedFiles(const MCAddedFiles& files)
{
    _AddedFiles = files;
}

const MCAddedFiles& MCDiskFileSource::AddedFiles() const
{
    return _AddedFiles;
}

std::optional<std::filesystem::path> MCDiskFileSource::InAddedMaps(std::string_view gamePath) const
{
    if (_AddedFiles.empty() || !_CampaignRoots.empty())
    {
        return std::nullopt;
    }

    const auto found = _AddedFiles.find(AddedKey(gamePath));
    return found != _AddedFiles.end() ? std::optional(found->second) : std::nullopt;
}

void MCDiskFileSource::SetCampaignRoots(const std::filesystem::path& package, const std::filesystem::path& writes,
                                        std::span<const std::filesystem::path> bases)
{
    _CampaignRoots.clear();

    // Bases without a package lie over nothing: the game's own data.
    if (!package.empty())
    {
        _CampaignRoots.push_back(package);
        _CampaignRoots.insert(_CampaignRoots.end(), bases.begin(), bases.end());
    }

    _CampaignWriteRoot = writes;
}

const std::filesystem::path& MCDiskFileSource::CampaignRoot() const
{
    static const std::filesystem::path None;
    return _CampaignRoots.empty() ? None : _CampaignRoots.front();
}

std::span<const std::filesystem::path> MCDiskFileSource::CampaignBaseRoots() const
{
    return _CampaignRoots.empty() ? std::span<const std::filesystem::path>() : std::span(_CampaignRoots).subspan(1);
}

const std::filesystem::path& MCDiskFileSource::CampaignWriteRoot() const
{
    return _CampaignWriteRoot;
}

std::optional<std::filesystem::path> MCDiskFileSource::InLauncherFolder(std::string_view gamePath) const
{
    if (_LauncherRoot.empty() || IsAbsoluteGamePath(gamePath) || !MCFileSystem::IsLauncherContent(gamePath))
    {
        return std::nullopt;
    }

    std::filesystem::path launcher = ResolveFrom(_LauncherRoot, gamePath);
    std::error_code error;
    return std::filesystem::is_regular_file(launcher, error) ? std::optional(std::move(launcher)) : std::nullopt;
}

std::filesystem::path MCDiskFileSource::Resolve(std::string_view gamePath)
{
    if (HasOverlay(gamePath))
    {
        std::filesystem::path user = ResolveFrom(OverlayFor(gamePath), gamePath);
        std::error_code error;

        if (std::filesystem::exists(user, error) || OverlayOnly(gamePath))
        {
            return user;
        }
    }

    // Port-only (Redux HD's fan campaigns): the package's files over its bases' and theirs over the install's, as its
    // authors copied them over their game folder.
    if (std::optional<std::filesystem::path> package = InCampaignFolder(gamePath))
    {
        return std::move(*package);
    }

    if (std::optional<std::filesystem::path> launcher = InLauncherFolder(gamePath))
    {
        return std::move(*launcher);
    }

    if (std::optional<std::filesystem::path> added = InAddedMaps(gamePath))
    {
        return std::move(*added);
    }

    return ResolveFrom(_Root, gamePath);
}

std::filesystem::path MCDiskFileSource::ResolveWrite(std::string_view gamePath, bool copyExisting)
{
    if (!HasOverlay(gamePath))
    {
        return ResolveFrom(_Root, gamePath);
    }

    std::filesystem::path user = ResolveFrom(OverlayFor(gamePath), gamePath);
    std::error_code error;
    std::filesystem::create_directories(user.parent_path(), error);

    if (copyExisting && !OverlayOnly(gamePath) && !std::filesystem::exists(user, error))
    {
        // The copy the game reads: a fan campaign's (its package's, else a base's), else a launcher's map or mod, else
        // an added map's, else the install's (none but the user folder's is ever written).
        const std::filesystem::path installed = InCampaignFolder(gamePath).value_or(
            InLauncherFolder(gamePath).value_or(InAddedMaps(gamePath).value_or(ResolveFrom(_Root, gamePath))));

        if (std::filesystem::is_regular_file(installed, error))
        {
            std::filesystem::copy_file(installed, user, error);
        }
    }

    return user;
}

bool MCDiskFileSource::MakeDirectory(std::string_view gamePath)
{
    const std::filesystem::path folder = ResolveWrite(gamePath, false);
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    return std::filesystem::is_directory(folder, error);
}

bool MCDiskFileSource::RemoveDirectory(std::string_view gamePath)
{
    const std::filesystem::path folder = ResolveWrite(gamePath, false);
    std::error_code error;

    if (!std::filesystem::is_directory(folder, error) || !std::filesystem::is_empty(folder, error))
    {
        return false;
    }

    return std::filesystem::remove(folder, error);
}

std::vector<std::string> MCDiskFileSource::FindFiles(std::string_view gamePattern)
{
    std::vector<std::string> names;

    for (MCFoundFile& file : FindFileSources(gamePattern))
    {
        names.push_back(std::move(file.Name));
    }

    return names;
}

std::vector<MCFoundFile> MCDiskFileSource::FindFileSources(std::string_view gamePattern)
{
    std::string folder(gamePattern);
    std::string pattern = folder;
    const size_t slash = folder.find_last_of("\\/");

    if (slash == std::string::npos)
    {
        folder.clear();
    }
    else
    {
        pattern = folder.substr(slash + 1);
        folder.resize(slash);
    }

    std::vector<MCFoundFile> files;

    if (HasOverlay(gamePattern))
    {
        AddMatches(ResolveFrom(OverlayFor(gamePattern), folder), pattern, files, &MCFoundFile::InUserFolder);
    }

    // In a fan campaign, its saves are its own: its packages' and the install's aren't listed.
    const auto notOverlayOnly = [this, &folder](std::string_view name) { return !OverlayOnly(InFolder(folder, name)); };

    // A fan campaign's package lists as the game's data, but for what it may not give; then each package it sits on,
    // top down, a name listed already keeping the upper one's spelling (AddMatches).
    if (!IsAbsoluteGamePath(gamePattern))
    {
        for (const std::filesystem::path& root : _CampaignRoots)
        {
            AddMatches(ResolveFrom(root, folder), pattern, files, &MCFoundFile::InGameFolder,
                       [this, &folder](std::string_view name) { return PackageMayGive(InFolder(folder, name)); });
        }
    }

    // A launcher's folder lists only its maps and mods.
    if (!_LauncherRoot.empty() && !IsAbsoluteGamePath(gamePattern))
    {
        AddMatches(ResolveFrom(_LauncherRoot, folder), pattern, files, &MCFoundFile::InLauncherFolder,
                   [&folder](std::string_view name)
                   { return MCFileSystem::IsLauncherContent(InFolder(folder, name)); });
    }

    // Port-only (Redux HD): the added maps list as the game's data.
    if (_CampaignRoots.empty())
    {
        const std::string within = AddedKey(InFolder(folder, ""));

        for (auto added = _AddedFiles.lower_bound(within);
             added != _AddedFiles.end() && added->first.starts_with(within); ++added)
        {
            if (const std::string name = added->first.substr(within.size()); !name.contains('\\'))
            {
                AddMatch(name, pattern, files, &MCFoundFile::InGameFolder);
            }
        }
    }

    AddMatches(ResolveFrom(_Root, folder), pattern, files, &MCFoundFile::InGameFolder, notOverlayOnly);
    std::ranges::sort(files, MCFileSystem::NameLess, &MCFoundFile::Name);
    return files;
}

bool MCDiskFileSource::Exists(std::string_view gamePath)
{
    std::error_code error;
    return std::filesystem::is_regular_file(Resolve(gamePath), error);
}

bool MCDiskFileSource::RemoveFile(std::string_view gamePath)
{
    std::error_code error;
    return std::filesystem::remove(ResolveWrite(gamePath, false), error);
}

bool MCDiskFileSource::RemoveSave(std::string_view gamePath)
{
    std::error_code error;

    if (HasOverlay(gamePath))
    {
        std::filesystem::remove(ResolveFrom(OverlayFor(gamePath), gamePath), error);
    }

    // In a fan campaign, the game writes its campaign's folder alone: the install's saves are the game's own
    // campaigns'.
    if (_CampaignWriteRoot.empty())
    {
        std::filesystem::remove(ResolveFrom(_Root, gamePath), error);
    }

    return !Exists(gamePath);
}

bool MCDiskFileSource::RenameFile(std::string_view fromGamePath, std::string_view toGamePath)
{
    std::error_code error;
    std::filesystem::rename(ResolveWrite(fromGamePath, true), ResolveWrite(toGamePath, false), error);
    return !error;
}

bool MCDiskFileSource::CopyFile(std::string_view fromGamePath, std::string_view toGamePath)
{
    std::error_code error;
    return std::filesystem::copy_file(Resolve(fromGamePath), ResolveWrite(toGamePath, false),
                                      std::filesystem::copy_options::overwrite_existing, error);
}

namespace
{
    /// <summary>
    /// The UTF-8 characters longer than a byte (Unicode's table 3-7), by their first byte: how long, and what their second
    /// byte may be, which leaves out a character spelled longer than it needs, half a surrogate pair and those past the
    /// last.
    /// </summary>
    struct MCUtf8Kind
    {
        uint8_t First = 0;
        uint8_t Last = 0;
        uint8_t NextFirst = 0;
        uint8_t NextLast = 0;
        size_t Length = 0;
    };

    constexpr uint8_t FirstNonAscii = 0x80;
    constexpr uint8_t LastContinuing = 0xBF;
    constexpr std::array<MCUtf8Kind, 8> Utf8Kinds = {{{0xC2, 0xDF, FirstNonAscii, LastContinuing, 2},
                                                      {0xE0, 0xE0, 0xA0, LastContinuing, 3},
                                                      {0xE1, 0xEC, FirstNonAscii, LastContinuing, 3},
                                                      {0xED, 0xED, FirstNonAscii, 0x9F, 3},
                                                      {0xEE, 0xEF, FirstNonAscii, LastContinuing, 3},
                                                      {0xF0, 0xF0, 0x90, LastContinuing, 4},
                                                      {0xF1, 0xF3, FirstNonAscii, LastContinuing, 4},
                                                      {0xF4, 0xF4, FirstNonAscii, 0x8F, 4}}};
    /// <summary>The most bytes one character takes in UTF-8.</summary>
    constexpr size_t Utf8Most = 4;

    /// <summary>How many bytes the UTF-8 character at <paramref name="text"/>'s start takes (none there: 0).</summary>
    size_t Utf8LengthAt(std::string_view text)
    {
        const auto within = [text](size_t at, uint8_t first, uint8_t last)
        {
            return at < text.size() && static_cast<uint8_t>(text[at]) >= first &&
                   static_cast<uint8_t>(text[at]) <= last;
        };

        if (within(0, 0, FirstNonAscii - 1))
        {
            return 1;
        }

        const auto kind = std::ranges::find_if(Utf8Kinds, [&within](const MCUtf8Kind& any)
                                               { return within(0, any.First, any.Last); });

        if (kind == Utf8Kinds.end() || !within(1, kind->NextFirst, kind->NextLast))
        {
            return 0;
        }

        for (size_t at = 2; at < kind->Length; ++at)
        {
            if (!within(at, FirstNonAscii, LastContinuing))
            {
                return 0;
            }
        }

        return kind->Length;
    }
}

namespace MCFileSystem
{
    std::string_view WholeCharacters(std::string_view text, size_t most)
    {
        if (text.size() <= most)
        {
            return text;
        }

        // A UTF-8 character's bytes past its first are 10xxxxxx.
        constexpr unsigned char ContinuationMask = 0xC0;
        constexpr unsigned char ContinuationBits = 0x80;
        size_t end = most;

        while (end > 0 && (static_cast<unsigned char>(text[end]) & ContinuationMask) == ContinuationBits)
        {
            end--;
        }

        return text.substr(0, end);
    }

    std::string MendUtf8(std::string_view text)
    {
        std::string mended;
        mended.reserve(text.size());

        while (!text.empty())
        {
            const size_t length = Utf8LengthAt(text);

            if (length > 0)
            {
                mended += text.substr(0, length);
                text.remove_prefix(length);
                continue;
            }

            std::array<char, Utf8Most> utf8{};
            const char* end =
                SDL_UCS4ToUTF8(MCInput::Windows1252ToCodePoint(static_cast<uint8_t>(text.front())), utf8.data());
            mended.append(utf8.data(), static_cast<size_t>(end - utf8.data()));
            text.remove_prefix(1);
        }

        return mended;
    }

    std::filesystem::path FromUtf8(std::string_view text)
    {
        const std::string mended = MendUtf8(text);
        return std::filesystem::path(std::u8string(mended.begin(), mended.end()));
    }

    namespace
    {
        MCFileSource& Files()
        {
            return MCGameContext::Current().Files();
        }
    }

    /// <summary>Case-insensitive DOS wildcard match (<c>*</c> and <c>?</c>).</summary>
    bool WildcardMatch(std::string_view pattern, std::string_view name)
    {
        if (pattern.empty())
        {
            return name.empty();
        }

        if (pattern.front() == '*')
        {
            for (size_t skipped = 0;; ++skipped)
            {
                if (WildcardMatch(pattern.substr(1), name.substr(skipped)))
                {
                    return true;
                }

                if (skipped == name.size())
                {
                    return false;
                }
            }
        }

        if (name.empty())
        {
            return false;
        }

        if (pattern.front() != '?' && std::tolower(static_cast<unsigned char>(pattern.front())) !=
                                          std::tolower(static_cast<unsigned char>(name.front())))
        {
            return false;
        }

        return WildcardMatch(pattern.substr(1), name.substr(1));
    }

    std::optional<uint64_t> RaiseOpenFileLimit()
    {
#if defined(_WIN32)
        return std::nullopt;
#else
        rlimit limit{};

        if (getrlimit(RLIMIT_NOFILE, &limit) != 0)
        {
            SDL_Log("Open files: the limit can't be read: %s", std::strerror(errno));
            return std::nullopt;
        }

        const auto shown = [](rlim_t value)
        { return value == RLIM_INFINITY ? std::string("unlimited") : std::to_string(value); };
        rlim_t most = limit.rlim_max;
#if defined(OPEN_MAX)
        most = std::min<rlim_t>(most, OPEN_MAX);
#endif

        if (limit.rlim_cur >= most)
        {
            SDL_Log("Open files: up to %s", shown(limit.rlim_cur).c_str());
            return static_cast<uint64_t>(limit.rlim_cur);
        }

        const rlim_t was = limit.rlim_cur;
        limit.rlim_cur = most;

        if (setrlimit(RLIMIT_NOFILE, &limit) != 0)
        {
            SDL_Log("Open files: up to %s, not raised to %s (most %s): %s", shown(was).c_str(), shown(most).c_str(),
                    shown(limit.rlim_max).c_str(), std::strerror(errno));
            return static_cast<uint64_t>(was);
        }

        SDL_Log("Open files: up to %s (was %s)", shown(most).c_str(), shown(was).c_str());
        return static_cast<uint64_t>(most);
#endif
    }

    std::optional<uint64_t> OpenFileLimit()
    {
#if defined(_WIN32)
        return std::nullopt;
#else
        rlimit limit{};
        return getrlimit(RLIMIT_NOFILE, &limit) == 0 ? std::optional<uint64_t>(limit.rlim_cur) : std::nullopt;
#endif
    }

    bool NameLess(std::string_view a, std::string_view b)
    {
        if (std::ranges::lexicographical_compare(a, b, {}, AsciiUpper, AsciiUpper))
        {
            return true;
        }

        if (std::ranges::lexicographical_compare(b, a, {}, AsciiUpper, AsciiUpper))
        {
            return false;
        }

        return std::ranges::lexicographical_compare(a, b, {}, Byte, Byte);
    }

    void SetGameRoot(const std::filesystem::path& root)
    {
        Files().SetGameRoot(root);
    }

    const std::filesystem::path& GameRoot()
    {
        return Files().GameRoot();
    }

    void SetUserRoot(const std::filesystem::path& root)
    {
        Files().SetUserRoot(root);
    }

    const std::filesystem::path& UserRoot()
    {
        return Files().UserRoot();
    }

    void SetLauncherRoot(const std::filesystem::path& root)
    {
        Files().SetLauncherRoot(root);
    }

    const std::filesystem::path& LauncherRoot()
    {
        return Files().LauncherRoot();
    }

    void SetAddedFiles(const MCAddedFiles& files)
    {
        Files().SetAddedFiles(files);
    }

    const MCAddedFiles& AddedFiles()
    {
        return Files().AddedFiles();
    }

    bool IsAddedFile(std::string_view gamePath)
    {
        // In a fan campaign none is played: its own files may have the same paths.
        return CampaignRoot().empty() && AddedFiles().contains(AddedKey(gamePath));
    }

    void SetCampaignRoots(const std::filesystem::path& package, const std::filesystem::path& writes,
                          std::span<const std::filesystem::path> bases)
    {
        Files().SetCampaignRoots(package, writes, bases);
    }

    const std::filesystem::path& CampaignRoot()
    {
        return Files().CampaignRoot();
    }

    std::span<const std::filesystem::path> CampaignBaseRoots()
    {
        return Files().CampaignBaseRoots();
    }

    const std::filesystem::path& CampaignWriteRoot()
    {
        return Files().CampaignWriteRoot();
    }

    bool IsPlayersFile(std::string_view gamePath)
    {
        if (IsAbsoluteGamePath(gamePath))
        {
            return false;
        }

        std::vector<std::string> parts = SplitGamePath(gamePath);
        std::erase(parts, ".");
        return parts.size() == 1 && IsKind(parts[0], PlayersKind) && !MCIEquals(parts[0], GameSettingsFile);
    }

    bool IsLauncherContent(std::string_view gamePath)
    {
        if (IsAbsoluteGamePath(gamePath))
        {
            return false;
        }

        std::vector<std::string> parts = SplitGamePath(gamePath);
        std::erase(parts, ".");

        // An archive in the folder's root, but the original's five.
        if (parts.size() == 1)
        {
            return IsKind(parts[0], ArchiveKind) &&
                   std::ranges::none_of(BaseArchives, [&](std::string_view base) { return MCIEquals(parts[0], base); });
        }

        // A mission in data\savegame.
        return parts.size() == MissionFolder.size() + 1 && IsKind(parts.back(), MissionKind) &&
               std::ranges::equal(std::span(parts).first(MissionFolder.size()), MissionFolder, MCIEquals);
    }

    bool SetSettingsRoot(const std::filesystem::path& root)
    {
        SettingsFolder().clear();

        if (root.empty())
        {
            return false;
        }

        std::error_code error;
        std::filesystem::create_directories(root, error);

        // The settings are opened by the game's own paths, which reach a drive's root and never a network share's
        // (\\server\share): a folder they don't reach, or one that can't be made, leaves them in the user folder.
        if (!std::filesystem::equivalent(Resolve(ToUtf8(root)), root, error))
        {
            SDL_Log("Settings: the player's folder (%s) can't be made, or the game's paths don't reach it: the user "
                    "folder keeps them",
                    ToUtf8(root).c_str());
            return false;
        }

        SettingsFolder() = root;
        return true;
    }

    std::string SettingsToRead(std::string_view name)
    {
        const std::filesystem::path& root = SettingsFolder();

        if (root.empty())
        {
            return std::string(name);
        }

        // Found without regard to case, as the save finds the file it replaces.
        const std::filesystem::path path = root / FromUtf8(name);
        std::error_code error;
        return std::filesystem::is_regular_file(Resolve(ToUtf8(path)), error) ? ToUtf8(path) : std::string(name);
    }

    std::string SettingsToWrite(std::string_view name)
    {
        const std::filesystem::path& root = SettingsFolder();
        return root.empty() ? std::string(name) : ToUtf8(root / FromUtf8(name));
    }

    std::filesystem::path Resolve(std::string_view gamePath)
    {
        return Files().Resolve(gamePath);
    }

    std::filesystem::path AsOnDisk(std::filesystem::path path)
    {
#ifdef __linux__
        // Whole (--data may have given the game's folder as a relative one), so it's looked for from the disk's root and
        // never by way of Resolve: the read-ahead's threads ask while the game's changes the campaign's folders.
        std::error_code error;
        const std::filesystem::path whole = std::filesystem::absolute(path, error);

        if (!error)
        {
            return ResolveFrom({}, ToUtf8(whole));
        }
#endif

        return path;
    }

    bool IsContainedPath(std::string_view gamePath)
    {
        if (gamePath.empty() || IsAbsoluteGamePath(gamePath) || gamePath.find(':') != std::string_view::npos)
        {
            return false;
        }

        return std::ranges::none_of(SplitGamePath(gamePath), [](const std::string& part) { return part == ".."; });
    }

    std::filesystem::path ResolveWrite(std::string_view gamePath, bool copyExisting)
    {
        // Port-only: a file about to be written is looked for again by its next open (lib/MCFilesAhead.h).
        MCFilesAhead::Drop(gamePath);
        return Files().ResolveWrite(gamePath, copyExisting);
    }

    bool MakeDirectory(std::string_view gamePath)
    {
        return Files().MakeDirectory(gamePath);
    }

    void ShowFolder(const std::filesystem::path& folder)
    {
        std::error_code error;
        const std::string path = ToUtf8(std::filesystem::absolute(folder, error));
#if defined(_WIN32)
        // The shell opens a folder by its own path, whatever its alphabet.
        const std::string& address = path;
#else
        // A file URL: what isn't a URL's is escaped by the system, but for the letters that mean something in one.
        std::string address = "file://";

        for (const char letter : path)
        {
            address += std::string_view("%#?").contains(letter) ? std::format("%{:02X}", static_cast<int>(letter))
                                                                : std::string(1, letter);
        }
#endif

        if (!SDL_OpenURL(address.c_str()))
        {
            SDL_Log("The folder %s didn't open: %s", path.c_str(), SDL_GetError());
        }
    }

    bool RemoveDirectory(std::string_view gamePath)
    {
        return Files().RemoveDirectory(gamePath);
    }

    std::vector<std::string> FindFiles(std::string_view gamePattern)
    {
        return Files().FindFiles(gamePattern);
    }

    std::vector<MCFoundFile> FindFileSources(std::string_view gamePattern)
    {
        return Files().FindFileSources(gamePattern);
    }

    std::optional<std::span<const uint8_t>> FindImage(std::string_view gamePath)
    {
        return Files().FindImage(gamePath);
    }

    void PutImage(std::string_view gamePath, MCImageMaker make)
    {
        MCFilesAhead::Drop(gamePath);
        MCPutImages& images = PutImages();
        const std::scoped_lock lock(images.Lock);
        images.Files.insert_or_assign(PutKey(gamePath), MCPutImage{.Make = std::move(make)});
        images.Any = true;
    }

    std::optional<std::vector<uint8_t>> PutImageAt(std::string_view gamePath)
    {
        MCPutImages& images = PutImages();

        if (!images.Any)
        {
            return std::nullopt;
        }

        const std::scoped_lock lock(images.Lock);
        const auto found = images.Files.find(PutKey(gamePath));

        if (found == images.Files.end())
        {
            return std::nullopt;
        }

        if (!found->second.Made.has_value())
        {
            found->second.Made.emplace(found->second.Make ? found->second.Make() : std::nullopt);
        }

        return *found->second.Made;
    }

    bool PutsImage(std::string_view gamePath)
    {
        MCPutImages& images = PutImages();

        if (!images.Any)
        {
            return false;
        }

        const std::scoped_lock lock(images.Lock);
        return images.Files.contains(PutKey(gamePath));
    }

    void ClearPutImages()
    {
        MCPutImages& images = PutImages();
        const std::scoped_lock lock(images.Lock);
        images.Files.clear();
        images.Any = false;
    }

    bool Exists(std::string_view gamePath)
    {
        return Files().Exists(gamePath);
    }

    bool RemoveFile(std::string_view gamePath)
    {
        MCFilesAhead::Drop(gamePath);
        return Files().RemoveFile(gamePath);
    }

    bool RemoveSave(std::string_view gamePath)
    {
        MCFilesAhead::Drop(gamePath);
        return Files().RemoveSave(gamePath);
    }

    bool RenameFile(std::string_view fromGamePath, std::string_view toGamePath)
    {
        MCFilesAhead::Drop(fromGamePath);
        MCFilesAhead::Drop(toGamePath);
        return Files().RenameFile(fromGamePath, toGamePath);
    }

    bool CopyFile(std::string_view fromGamePath, std::string_view toGamePath)
    {
        MCFilesAhead::Drop(toGamePath);
        return Files().CopyFile(fromGamePath, toGamePath);
    }
}
