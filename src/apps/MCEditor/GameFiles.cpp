#include "stdafx.h"
#include "GameFiles.h"
#include "EditorPath.h"
#include "lib/ffile.h"
#include "lib/MCLz.h"
#include "logistics/MCAddedMaps.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>
#include <span>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
    constexpr std::string_view ARCHIVE_EXTENSION = ".fst";
    constexpr char SEPARATOR = '\\';
    /// <summary>Where a map's heights are, whose name is its ground's.</summary>
    constexpr std::string_view GROUND_FOLDER = "data\\terrain\\";
    constexpr std::string_view GROUND_EXTENSION = ".elv";
    /// <summary>
    /// The largest file taken from an archive, in bytes: what a damaged directory says isn't trusted. The largest of the
    /// maps' and missions' is under a megabyte.
    /// </summary>
    constexpr size_t LARGEST_FILE = 64 * 1024 * 1024;

    std::string lower(std::string_view text)
    {
        std::string result(text);
        std::ranges::transform(result, result.begin(),
                               [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        return result;
    }

    /// <summary>
    /// A file's name in the system's code page, which the editor's own strings are in; none for a name it can't spell,
    /// which no map or archive of the game's has.
    /// </summary>
    std::optional<std::string> spelled(const fs::path& name)
    {
        try
        {
            return name.string();
        }
        catch (const std::system_error&)
        {
            return std::nullopt;
        }
    }

    /// <summary>A path's name without <paramref name="extension"/>, or none when it hasn't that extension.</summary>
    std::optional<std::string> nameWithout(std::string_view name, std::string_view extension)
    {
        const std::string whole = lower(name);

        if (whole.size() <= extension.size() || !whole.ends_with(lower(extension)))
        {
            return std::nullopt;
        }

        return whole.substr(0, whole.size() - extension.size());
    }

    /// <summary>The names in <paramref name="folder"/> with <paramref name="extension"/> of <paramref name="files"/>, by path.</summary>
    template <typename Entries>
    std::vector<std::string> namesIn(const Entries& files, std::string_view folder, std::string_view extension)
    {
        std::vector<std::string> names;
        const std::string start = lower(folder) + SEPARATOR;

        for (auto entry = files.lower_bound(start); entry != files.end() && entry->first.starts_with(start); ++entry)
        {
            const std::string_view rest = std::string_view(entry->first).substr(start.size());

            if (std::optional<std::string> name = nameWithout(rest, extension);
                name.has_value() && rest.find(SEPARATOR) == std::string_view::npos)
            {
                names.push_back(std::move(*name));
            }
        }

        return names;
    }
}

GameFiles::GameFiles(const CString& folder) : _folder(folder)
{
    if (_folder.IsEmpty() || _folder[_folder.GetLength() - 1] != SEPARATOR)
    {
        _folder += SEPARATOR;
    }

    std::vector<fs::path> archives;
    std::error_code error;

    for (fs::directory_iterator entry(filePath(_folder), error), end; !error && entry != end; entry.increment(error))
    {
        if (const std::optional<std::string> name = spelled(entry->path().filename());
            name.has_value() && lower(*name).ends_with(ARCHIVE_EXTENSION))
        {
            archives.push_back(entry->path());
        }
    }

    // In name order, as the game takes them: the first with a path has it.
    std::ranges::sort(archives, {}, [](const fs::path& archive) { return lower(archive.filename().string()); });
    std::ranges::for_each(archives, [this](const fs::path& archive) { readDirectory(archive); });
    readAddedMaps();
}

void GameFiles::readAddedMaps()
{
    for (MCAddedMaps::MCMap& map : MCAddedMaps::In({.Game = filePath(_folder)}))
    {
        if (!map.Why.empty() || map.List.Facts.Kind == MCMapPackage::MCKind::Campaign)
        {
            continue;
        }

        std::string ground = map.List.Facts.File;

        for (const MCMapPackage::MCListedFile& file : map.List.Files)
        {
            std::string path = file.Path;
            std::ranges::replace(path, '/', SEPARATOR);

            if (path.starts_with(GROUND_FOLDER) && path.ends_with(GROUND_EXTENSION))
            {
                ground =
                    path.substr(GROUND_FOLDER.size(), path.size() - GROUND_FOLDER.size() - GROUND_EXTENSION.size());
            }

            _added.try_emplace(std::move(path),
                               AddedEntry{.package = _packages.size(), .size = static_cast<size_t>(file.Bytes)});
        }

        _packages.push_back(std::move(map.From));
        _addedMaps.push_back({.facts = std::move(map.List.Facts), .ground = std::move(ground)});
    }
}

void GameFiles::readDirectory(const fs::path& archive)
{
    std::ifstream file(archive, std::ios::binary);
    std::error_code error;
    const uintmax_t size = fs::file_size(archive, error);
    int32_t count = 0;

    if (error || !file.read(reinterpret_cast<char*>(&count), sizeof(count)) || count <= 0 ||
        static_cast<uintmax_t>(count) > size / sizeof(FILEENTRY))
    {
        return;
    }

    std::vector<FILEENTRY> directory(static_cast<size_t>(count));

    if (!file.read(reinterpret_cast<char*>(directory.data()),
                   static_cast<std::streamsize>(directory.size() * sizeof(FILEENTRY))))
    {
        return;
    }

    for (const FILEENTRY& record : directory)
    {
        const bool inFile = record.offset >= 0 && record.size >= 0 && record.realSize >= 0 &&
                            static_cast<uintmax_t>(record.offset) + static_cast<uintmax_t>(record.size) <= size;

        if (inFile && static_cast<size_t>(record.realSize) <= LARGEST_FILE)
        {
            const std::string_view path(record.name, strnlen(record.name, sizeof(record.name)));
            _entries.try_emplace(lower(path), Entry{.archive = _archives.size(),
                                                    .offset = static_cast<size_t>(record.offset),
                                                    .stored = static_cast<size_t>(record.size),
                                                    .unpacked = static_cast<size_t>(record.realSize)});
        }
    }

    _archives.push_back(archive);
}

CString GameFiles::loosePath(std::string_view gamePath) const
{
    return _folder + CString(std::string(gamePath).c_str());
}

bool GameFiles::isLoose(std::string_view gamePath) const
{
    std::error_code error;
    return fs::is_regular_file(filePath(loosePath(gamePath)), error);
}

bool GameFiles::isArchived(std::string_view gamePath) const
{
    return _entries.contains(lower(gamePath));
}

bool GameFiles::isAdded(std::string_view gamePath) const
{
    return _added.contains(lower(gamePath));
}

std::optional<size_t> GameFiles::sizeOf(std::string_view gamePath) const
{
    std::error_code error;

    if (const uintmax_t size = fs::file_size(filePath(loosePath(gamePath)), error); !error)
    {
        return static_cast<size_t>(size);
    }

    const std::string path = lower(gamePath);

    if (const auto entry = _entries.find(path); entry != _entries.end())
    {
        return entry->second.unpacked;
    }

    const auto added = _added.find(path);
    return added != _added.end() ? std::optional(added->second.size) : std::nullopt;
}

std::optional<std::vector<uint8_t>> GameFiles::read(std::string_view gamePath) const
{
    const auto readFrom = [](const fs::path& path, size_t offset, size_t size) -> std::optional<std::vector<uint8_t>>
    {
        std::ifstream file(path, std::ios::binary);
        std::vector<uint8_t> bytes(size);

        if (!file.seekg(static_cast<std::streamoff>(offset)) ||
            !file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
        {
            return std::nullopt;
        }

        return bytes;
    };

    if (isLoose(gamePath))
    {
        const fs::path path = filePath(loosePath(gamePath));
        std::error_code error;
        const uintmax_t size = fs::file_size(path, error);
        return error || size > LARGEST_FILE ? std::nullopt : readFrom(path, 0, static_cast<size_t>(size));
    }

    const std::string path = lower(gamePath);
    const auto found = _entries.find(path);

    if (found == _entries.end())
    {
        return readAdded(path);
    }

    const Entry& entry = found->second;
    std::optional<std::vector<uint8_t>> stored = readFrom(_archives[entry.archive], entry.offset, entry.stored);

    if (!stored.has_value() || entry.stored == entry.unpacked)
    {
        return stored;
    }

    std::vector<uint8_t> bytes(entry.unpacked);
    const int32_t unpacked = LZDecomp(std::span<uint8_t>(bytes), std::span<const uint8_t>(*stored));
    return unpacked >= 0 && static_cast<size_t>(unpacked) == entry.unpacked ? std::optional(std::move(bytes))
                                                                            : std::nullopt;
}

std::optional<std::vector<uint8_t>> GameFiles::readAdded(const std::string& path) const
{
    const auto found = _added.find(path);

    if (found == _added.end())
    {
        return std::nullopt;
    }

    const size_t number = found->second.package;

    if (!_lastPackage.has_value() || _lastPackage->first != number)
    {
        // Read again, checked again: one changed since its list was read isn't taken.
        MCMapPackage::MCResult<MCMapPackage::MCPackage> package = MCMapPackage::Read(_packages[number]);

        if (!package.has_value())
        {
            return std::nullopt;
        }

        _lastPackage.emplace(number, std::move(*package));
    }

    std::string listed = path;
    std::ranges::replace(listed, SEPARATOR, '/');
    const std::vector<MCMapPackage::MCMapFile>& files = _lastPackage->second.Files;
    const auto file = std::ranges::find(files, listed, &MCMapPackage::MCMapFile::Path);
    return file != files.end() ? std::optional(file->Bytes) : std::nullopt;
}

std::vector<std::string> GameFiles::looseNames(std::string_view folder, std::string_view extension) const
{
    std::set<std::string> names;
    std::error_code error;

    for (fs::directory_iterator entry(filePath(loosePath(folder)), error), end; !error && entry != end;
         entry.increment(error))
    {
        const std::optional<std::string> file = spelled(entry->path().filename());

        if (std::optional<std::string> name = file.has_value() ? nameWithout(*file, extension) : std::nullopt;
            name.has_value())
        {
            names.insert(std::move(*name));
        }
    }

    return {names.begin(), names.end()};
}

std::vector<std::string> GameFiles::archivedNames(std::string_view folder, std::string_view extension) const
{
    return namesIn(_entries, folder, extension);
}

std::vector<std::string> GameFiles::addedNames(std::string_view folder, std::string_view extension) const
{
    return namesIn(_added, folder, extension);
}
