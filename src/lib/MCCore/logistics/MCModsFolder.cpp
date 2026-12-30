// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH).

#include "logistics/MCModsFolder.h"

#include "lib/MCJsonText.h"
#include "lib/MCSha256.h"
#include "logistics/MCMapPackage.h"
#include "platform/MCUtf8Path.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <optional>
#include <random>
#include <set>
#include <system_error>
#include <utility>

namespace
{
    constexpr std::string_view ZipExtension = ".zip";
    constexpr std::string_view ModsMember = "mods";
    constexpr std::string_view NameMember = "name";
    constexpr std::string_view OnMember = "on";
    /// <summary>What a file or folder is called until it's whole.</summary>
    constexpr std::string_view UnfinishedSuffix = ".new";
    constexpr size_t FolderDigits = 32;
    constexpr std::chrono::hours KeptUnused{24 * 14};
    constexpr std::array<std::string_view, 5> GameArchives = {"art.fst", "misc.fst", "mission.fst", "shapes.fst",
                                                              "terrain.fst"};

    std::string NameOf(const std::filesystem::path& path)
    {
        return MCFileSystem::ToUtf8(path.filename());
    }

    bool IsHidden(std::string_view name)
    {
        return name.starts_with('.') || MCMapPackage::Lowered(name) == "desktop.ini" ||
               MCMapPackage::Lowered(name) == "thumbs.db" || MCMapPackage::Lowered(name) == "__macosx";
    }

    void SortByName(std::vector<std::string>& names)
    {
        std::ranges::sort(names, {},
                          [](const std::string& name) { return std::pair(MCMapPackage::Lowered(name), name); });
    }

    std::filesystem::path Unfinished(std::filesystem::path path)
    {
        path += std::format(".{:08x}{}", std::random_device()(), UnfinishedSuffix);
        return path;
    }

    /// <summary>A file's path in the game as the game's files are asked for: <c>data\objects\compbas.csv</c>.</summary>
    std::string GamePathOf(std::string path)
    {
        std::ranges::replace(path, '/', '\\');
        return path;
    }

    std::string PrintOf(const std::map<std::string, std::vector<uint8_t>, std::less<>>& files)
    {
        std::string all;

        for (const auto& [path, bytes] : files)
        {
            all += std::format("{}\n{}\n", path, MCSha256::Hex(MCSha256::Of(bytes)));
        }

        return MCSha256::Hex(MCSha256::Of(std::span(reinterpret_cast<const uint8_t*>(all.data()), all.size())))
            .substr(0, FolderDigits);
    }

    bool IsWhole(const std::filesystem::path& folder,
                 const std::map<std::string, std::vector<uint8_t>, std::less<>>& files)
    {
        return std::ranges::all_of(files,
                                   [&folder](const auto& file)
                                   {
                                       std::error_code error;
                                       const uintmax_t size = std::filesystem::file_size(
                                           folder / MCFileSystem::FromUtf8(file.first), error);
                                       return !error && size == file.second.size();
                                   });
    }

    void ClearUnused(const std::filesystem::path& unpacked, const std::filesystem::path& used)
    {
        std::error_code error;
        std::vector<std::filesystem::path> old;

        for (std::filesystem::directory_iterator entry(unpacked, error), end; !error && entry != end;
             entry.increment(error))
        {
            std::error_code failed;
            const auto written = std::filesystem::last_write_time(entry->path(), failed);

            if (!failed && entry->path() != used &&
                written < std::filesystem::file_time_type::clock::now() - KeptUnused)
            {
                old.push_back(entry->path());
            }
        }

        // One that can't go now goes another time.
        std::ranges::for_each(old,
                              [](const std::filesystem::path& folder)
                              {
                                  std::error_code ignored;
                                  std::filesystem::remove_all(folder, ignored);
                              });
    }
}

auto MCModsFolder::In(const std::filesystem::path& game) -> MCHeld
{
    MCHeld held;
    std::error_code error;

    for (std::filesystem::directory_iterator entry(game / MCFileSystem::FromUtf8(Folder), error), end;
         !error && entry != end; entry.increment(error))
    {
        const std::string name = NameOf(entry->path());
        std::error_code failed;

        if (IsHidden(name))
        {
            continue;
        }

        const bool isMod = entry->is_directory(failed) || MCMapPackage::Lowered(name).ends_with(ZipExtension);
        (isMod ? held.Mods : held.Loose).push_back(name);
    }

    SortByName(held.Mods);
    SortByName(held.Loose);
    return held;
}

std::vector<std::string> MCModsFolder::LooseInGame(const std::filesystem::path& game)
{
    const std::filesystem::path release = game / MCFileSystem::FromUtf8(MCModPackage::ReleaseFolder);
    std::vector<std::string> loose;
    std::error_code error;

    // Without the release's own copy there's no telling whose a file is.
    if (!std::filesystem::is_directory(release, error))
    {
        return loose;
    }

    for (std::filesystem::directory_iterator entry(game, error), end; !error && entry != end; entry.increment(error))
    {
        const std::string name = NameOf(entry->path());

        if (!std::ranges::contains(GameArchives, MCMapPackage::Lowered(name)))
        {
            continue;
        }

        std::error_code failed;
        const uintmax_t own = std::filesystem::file_size(release / entry->path().filename(), failed);

        if (!failed && own != entry->file_size(failed) && !failed)
        {
            loose.push_back(name);
        }
    }

    SortByName(loose);
    return loose;
}

auto MCModsFolder::Read(const std::filesystem::path& user) -> std::vector<MCListed>
{
    const std::optional<std::vector<uint8_t>> bytes = MCMapPackage::BytesOf(user / MCFileSystem::FromUtf8(ListName));
    const MCOrderedJson json =
        bytes.has_value() ? MCOrderedJson::parse(bytes->begin(), bytes->end(), nullptr, false) : MCOrderedJson();
    const auto mods = json.is_object() ? json.find(ModsMember) : json.end();
    std::vector<MCListed> list;

    if (!json.is_object() || mods == json.end() || !mods->is_array())
    {
        return list;
    }

    for (const MCOrderedJson& mod : *mods)
    {
        const auto name = mod.is_object() ? mod.find(NameMember) : mod.end();

        if (!mod.is_object() || name == mod.end() || !name->is_string())
        {
            continue;
        }

        // A name that isn't one thing's in the folder is no mod's.
        const std::filesystem::path file = MCFileSystem::FromUtf8(name->get<std::string>());

        if (file.empty() || file != file.filename() || file == "." || file == "..")
        {
            continue;
        }

        const auto on = mod.find(OnMember);
        list.push_back(
            {.Name = name->get<std::string>(), .On = on != mod.end() && on->is_boolean() && on->get<bool>()});
    }

    return list;
}

bool MCModsFolder::Write(const std::filesystem::path& user, std::span<const MCListed> list)
{
    constexpr int32_t Indent = 2;
    MCOrderedJson mods = MCOrderedJson::array();

    for (const MCListed& mod : list)
    {
        mods.push_back({{NameMember, mod.Name}, {OnMember, mod.On}});
    }

    // A name the disk has in no alphabet's letters is written with stand-ins, and is new at the next start.
    const std::string text =
        MCOrderedJson({{ModsMember, mods}}).dump(Indent, ' ', false, MCOrderedJson::error_handler_t::replace);
    const std::filesystem::path at = user / MCFileSystem::FromUtf8(ListName);
    const std::filesystem::path unfinished = Unfinished(at);
    std::error_code error;

    if (!MCMapPackage::WriteBytes(unfinished, std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size())))
    {
        return false;
    }

    std::filesystem::rename(unfinished, at, error);

    if (error)
    {
        std::error_code ignored;
        std::filesystem::remove(unfinished, ignored);
    }

    return !error;
}

auto MCModsFolder::Ordered(std::span<const MCListed> list, std::span<const std::string> mods) -> std::vector<MCListed>
{
    std::vector<MCListed> ordered;
    const auto isIn = [&ordered](const std::string& name)
    { return std::ranges::contains(ordered, name, &MCListed::Name); };

    for (const MCListed& mod : list)
    {
        if (std::ranges::contains(mods, mod.Name) && !isIn(mod.Name))
        {
            ordered.push_back(mod);
        }
    }

    for (const std::string& mod : mods)
    {
        if (!isIn(mod))
        {
            ordered.push_back({.Name = mod});
        }
    }

    return ordered;
}

std::string MCModsFolder::StampOf(const std::filesystem::path& mod)
{
    std::error_code error;
    std::set<std::string> lines;
    const auto add = [&lines, &mod](const std::filesystem::directory_entry& file)
    {
        std::error_code failed;
        const uintmax_t size = file.file_size(failed);
        const auto written = file.last_write_time(failed).time_since_epoch().count();
        lines.insert(std::format("{}\n{} {}\n", MCFileSystem::ToUtf8(file.path().lexically_relative(mod)), size,
                                 static_cast<int64_t>(written)));
    };

    if (!std::filesystem::is_directory(mod, error))
    {
        add(std::filesystem::directory_entry(mod, error));
    }
    else
    {
        std::filesystem::recursive_directory_iterator at(mod, error);

        // No more than a mod can hold: one with more isn't read either.
        for (; !error && at != std::filesystem::recursive_directory_iterator() &&
               lines.size() <= 2 * MCModPackage::MostFiles;
             at.increment(error))
        {
            if (std::error_code failed; at->is_regular_file(failed))
            {
                add(*at);
            }
        }
    }

    std::string stamp;
    std::ranges::for_each(lines, [&stamp](const std::string& line) { stamp += line; });
    return error ? std::string() : stamp;
}

auto MCModsFolder::Unpack(const std::filesystem::path& user,
                          const std::map<std::string, std::vector<uint8_t>, std::less<>>& files)
    -> std::expected<std::map<std::string, std::filesystem::path, std::less<>>, std::string>
{
    std::map<std::string, std::filesystem::path, std::less<>> laid;

    if (files.empty())
    {
        return laid;
    }

    const std::filesystem::path unpacked = user / MCFileSystem::FromUtf8(UnpackedFolder);
    const std::filesystem::path folder = unpacked / MCFileSystem::FromUtf8(PrintOf(files));
    std::error_code error;

    if (!IsWhole(folder, files))
    {
        const std::filesystem::path unfinished = Unfinished(folder);

        for (const auto& [path, bytes] : files)
        {
            const std::filesystem::path at = unfinished / MCFileSystem::FromUtf8(path);
            std::filesystem::create_directories(at.parent_path(), error);

            if (!MCMapPackage::WriteBytes(at, bytes))
            {
                std::filesystem::remove_all(unfinished, error);
                return std::unexpected(std::format("{} can't be written", path));
            }
        }

        // One there with a file missing, or another copy of the game's, made meanwhile.
        std::filesystem::remove_all(folder, error);
        std::filesystem::rename(unfinished, folder, error);

        if (error)
        {
            std::error_code ignored;
            std::filesystem::remove_all(unfinished, ignored);

            if (!IsWhole(folder, files))
            {
                return std::unexpected(error.message());
            }
        }
    }

    // Used today: its own time says so, for the clearing.
    std::filesystem::last_write_time(folder, std::filesystem::file_time_type::clock::now(), error);
    ClearUnused(unpacked, folder);

    for (const auto& [path, bytes] : files)
    {
        laid.emplace(GamePathOf(path), folder / MCFileSystem::FromUtf8(path));
    }

    return laid;
}
