// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "logistics/MCModsFolder.h"

#include "lib/MCJsonText.h"
#include "lib/MCSha256.h"
#include "logistics/MCMapPackage.h"
#include "platform/MCTrash.h"
#include "platform/MCUtf8Path.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <functional>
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

    /// <summary>
    /// The path <paramref name="text"/> spells: a name the disk gave, or one of the list's, which are UTF-8 as they are.
    /// </summary>
    std::filesystem::path PathOf(std::string_view text)
    {
        return std::u8string(text.begin(), text.end());
    }

    std::string NameOf(const std::filesystem::path& path)
    {
        return MCFileSystem::ToUtf8(path.filename());
    }

    bool IsHidden(std::string_view name)
    {
        return name.starts_with('.') || MCMapPackage::Lowered(name) == "desktop.ini" ||
               MCMapPackage::Lowered(name) == "thumbs.db" || MCMapPackage::Lowered(name) == "__macosx";
    }

    /// <summary>Whether what's called <paramref name="name"/> in the Mods folder is a mod: a folder or a zip.</summary>
    bool IsMod(std::string_view name, bool isFolder)
    {
        return !IsHidden(name) && (isFolder || MCMapPackage::Lowered(name).ends_with(ZipExtension));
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
                                       const uintmax_t size =
                                           std::filesystem::file_size(folder / PathOf(file.first), error);
                                       return !error && size == file.second.size();
                                   });
    }

    /// <summary>Takes <paramref name="names"/> out of the list in <paramref name="user"/>, if it's known and has them.</summary>
    /// <returns>Whether the list hasn't them now.</returns>
    bool Forget(const std::filesystem::path& user, std::span<const std::string> names)
    {
        std::vector<MCModsFolder::MCListed> list =
            user.empty() ? std::vector<MCModsFolder::MCListed>() : MCModsFolder::Read(user);
        const size_t gone = std::erase_if(list, [names](const MCModsFolder::MCListed& mod)
                                          { return std::ranges::contains(names, mod.Name); });
        return gone == 0 || MCModsFolder::Write(user, list);
    }

    constexpr std::string_view NotItsOwn = "Mods is a link to files of the game. Make it a folder of its own.";

    std::expected<void, std::string> ToTrash(const std::filesystem::path& mod)
    {
        const std::expected<void, std::string> trashed = MCTrash::Put(mod);
        return trashed.has_value() ? trashed
                                   : std::unexpected(std::format("{} can't be put in the {}: {}.", NameOf(mod),
                                                                 MCTrash::Name, trashed.error()));
    }

    /// <summary>Whether <paramref name="folder"/>, which may not be there yet, is in <paramref name="other"/> or is it.</summary>
    bool IsWithin(const std::filesystem::path& folder, const std::filesystem::path& other)
    {
        std::error_code error;
        const std::filesystem::path from = std::filesystem::weakly_canonical(folder, error)
                                               .lexically_relative(std::filesystem::weakly_canonical(other, error));
        return !error && !from.empty() && *from.begin() != "..";
    }

    /// <summary>
    /// Whether <paramref name="name"/> is one <see cref="MCModsFolder::Unpack"/> gives a folder, whole or unfinished: the
    /// only ones it clears, as the player may keep something else there, or have made it a link to a folder of theirs.
    /// </summary>
    bool IsUnpacked(std::string_view name)
    {
        const size_t digits = std::min(name.find_first_not_of("0123456789abcdef"), name.size());
        return digits == FolderDigits && (name.size() == digits || name.ends_with(UnfinishedSuffix));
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

            if (!failed && IsUnpacked(NameOf(entry->path())) && entry->path() != used &&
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

bool MCModsFolder::LeadsToGame(const std::filesystem::path& game)
{
    std::error_code error;
    const std::filesystem::path mods = game / PathOf(Folder);
    const std::filesystem::path leadsTo = std::filesystem::weakly_canonical(mods, error);
    return error || IsWithin(game, mods) ||
           (IsWithin(mods, game) && MCMapPackage::Lowered(NameOf(leadsTo)) != MCMapPackage::Lowered(Folder));
}

auto MCModsFolder::In(const std::filesystem::path& game) -> MCHeld
{
    MCHeld held;
    std::error_code error;

    for (std::filesystem::directory_iterator entry(game / PathOf(Folder), error), end; !error && entry != end;
         entry.increment(error))
    {
        const std::string name = NameOf(entry->path());
        std::error_code failed;

        if (IsHidden(name))
        {
            continue;
        }

        (IsMod(name, entry->is_directory(failed)) ? held.Mods : held.Loose).push_back(name);
    }

    SortByName(held.Mods);
    SortByName(held.Loose);
    return held;
}

std::vector<std::string> MCModsFolder::LooseInGame(const std::filesystem::path& game)
{
    const std::filesystem::path release = game / PathOf(MCModPackage::ReleaseFolder);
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
    const std::optional<std::vector<uint8_t>> bytes = MCMapPackage::BytesOf(user / PathOf(ListName));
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
        const std::filesystem::path file = PathOf(name->get<std::string>());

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
    return MCMapPackage::ReplaceBytes(user / PathOf(ListName),
                                      std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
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

auto MCModsFolder::Look(const std::filesystem::path& game, const std::filesystem::path& user, const MCModBase& base)
    -> std::vector<MCThere>
{
    std::vector<MCThere> mods;

    for (const MCListed& listed : Ordered(user.empty() ? std::vector<MCListed>() : Read(user), In(game).Mods))
    {
        MCThere& there = mods.emplace_back(
            MCThere{.Listed = listed, .At = game / PathOf(Folder) / PathOf(listed.Name), .Mod = {}, .Why = {}});
        std::expected<MCModPackage::MCMod, std::string> mod = MCModPackage::Read(there.At, base);

        if (mod.has_value())
        {
            there.Mod = std::move(*mod);
            there.Mod.Files.clear();
        }
        else
        {
            there.Why = mod.error();
        }
    }

    return mods;
}

auto MCModsFolder::Add(const std::filesystem::path& game, const std::filesystem::path& user,
                       const std::filesystem::path& from, const MCModBase& base) -> std::expected<MCAdded, std::string>
{
    const std::filesystem::path folder = game / PathOf(Folder);
    const std::string name = NameOf(from.has_filename() ? from : from.parent_path());
    std::error_code error;
    const bool isFolder = std::filesystem::is_directory(from, error);

    if (LeadsToGame(game))
    {
        return std::unexpected(std::string(NotItsOwn));
    }

    // It would be copied into itself.
    if (isFolder && IsWithin(folder, from))
    {
        return std::unexpected(std::format("The game's {} folder is in it. Name the mod's own folder.", Folder));
    }

    std::expected<MCModPackage::MCMod, std::string> mod = MCModPackage::Read(from, base);

    if (!mod.has_value())
    {
        return std::unexpected(mod.error());
    }

    if (!IsMod(name, isFolder))
    {
        return std::unexpected(std::format("A mod is a folder or a {} file.", ZipExtension));
    }

    MCAdded added{.Mod = std::move(*mod), .At = folder / PathOf(name)};
    const MCModPackage::MCFacts& facts = added.Mod.Facts;
    const auto hasItsFiles = [&added, &base](const std::filesystem::path& at)
    {
        const std::expected<MCModPackage::MCMod, std::string> there = MCModPackage::Read(at, base);
        return there.has_value() && there->Files == added.Mod.Files;
    };

    std::vector<std::string> replaced;

    for (const MCThere& there : Look(game, user, base))
    {
        const MCModPackage::MCFacts& its = there.Mod.Facts;
        const bool isSameMod = there.Why.empty() && !facts.Id.empty() && its.Id == facts.Id;
        const bool isSameName = MCMapPackage::Lowered(there.Listed.Name) == MCMapPackage::Lowered(name);

        if (!isSameMod && !isSameName)
        {
            continue;
        }

        if (there.Why.empty() && its == facts && hasItsFiles(there.At))
        {
            return MCAdded{.Mod = std::move(added.Mod), .At = there.At, .WasThere = true, .Replaced = std::nullopt};
        }

        if (!isSameMod)
        {
            return std::unexpected(
                std::format("{} has another {} already. Give this one another name.", Folder, there.Listed.Name));
        }

        if (MCMapPackage::IsEarlier(facts.Version, its.Version))
        {
            return std::unexpected(
                std::format("The game has version {} of it already, a newer one: {}.", its.Version, there.Listed.Name));
        }

        added.Replaced = its.Version;
        replaced.push_back(there.Listed.Name);
    }

    // A disk may take two names for one that aren't by their letters a to z alone.
    if (std::filesystem::exists(added.At, error) &&
        std::ranges::none_of(replaced, [&](const std::string& old)
                             { return std::filesystem::equivalent(folder / PathOf(old), added.At, error); }))
    {
        return std::unexpected(std::format("{} has another {} already. Give this one another name.", Folder, name));
    }

    // Hidden until it's whole: nobody's list has it.
    const std::filesystem::path unfinished = Unfinished(folder / PathOf("." + name));
    std::filesystem::create_directories(folder, error);
    // What a link leads to: links themselves aren't copied.
    const std::filesystem::path source = std::filesystem::canonical(from, error);

    if (!error)
    {
        std::filesystem::copy(source, unfinished,
                              std::filesystem::copy_options::recursive | std::filesystem::copy_options::skip_symlinks,
                              error);
    }

    std::expected<void, std::string> done =
        error ? std::expected<void, std::string>(std::unexpected(
                    std::format("{} can't be written: {}.", MCFileSystem::ToUtf8(added.At), error.message())))
              : std::expected<void, std::string>();
    // One of its name was on once, and is still in the list.
    std::vector<std::string> forgotten = replaced;
    forgotten.push_back(name);

    if (done.has_value() && !Forget(user, forgotten))
    {
        done = std::unexpected(std::format("{} can't be written.", MCFileSystem::ToUtf8(user / PathOf(ListName))));
    }

    for (const std::string& old : replaced)
    {
        done = done.has_value() ? ToTrash(folder / PathOf(old)) : done;
    }

    if (done.has_value())
    {
        std::filesystem::rename(unfinished, added.At, error);
        done = error ? std::unexpected(std::format(
                           "{} can't be written: {}.{}", MCFileSystem::ToUtf8(added.At), error.message(),
                           replaced.empty() ? "" : std::format(" The one before is in the {}.", MCTrash::Name)))
                     : done;
    }

    if (!done.has_value())
    {
        std::error_code ignored;
        std::filesystem::remove_all(unfinished, ignored);
        return std::unexpected(done.error());
    }

    return added;
}

auto MCModsFolder::Remove(const std::filesystem::path& game, const std::filesystem::path& user, std::string_view named,
                          const MCModBase& base) -> std::expected<MCThere, std::string>
{
    if (LeadsToGame(game))
    {
        return std::unexpected(std::string(NotItsOwn));
    }

    std::vector<MCThere> mods = Look(game, user, base);
    const std::string wanted = MCMapPackage::Lowered(named);
    // Its folder's or zip's own name first: two mods may call themselves the same, or one as another's zip is called.
    const std::array<std::function<bool(const MCThere&)>, 2> ways = {
        [&wanted](const MCThere& mod) { return MCMapPackage::Lowered(mod.Listed.Name) == wanted; },
        [&wanted](const MCThere& mod)
        {
            return MCMapPackage::Lowered(mod.Listed.Name) == std::format("{}{}", wanted, ZipExtension) ||
                   (mod.Why.empty() && MCMapPackage::Lowered(mod.Mod.Facts.Name) == wanted);
        }};

    for (const std::function<bool(const MCThere&)>& isIt : ways)
    {
        const auto found = std::ranges::find_if(mods, isIt);

        if (found == mods.end())
        {
            continue;
        }

        if (std::ranges::count_if(mods, isIt) > 1)
        {
            return std::unexpected(
                std::format("{} has more than one mod called {}. Give the name of its folder or zip.", Folder, named));
        }

        const std::expected<void, std::string> trashed = ToTrash(found->At);

        if (!trashed.has_value())
        {
            return std::unexpected(trashed.error());
        }

        // Without it the list only has one more name, which is no mod's: it goes the next time the game writes it.
        static_cast<void>(Forget(user, std::span(&found->Listed.Name, 1)));
        return std::move(*found);
    }

    return std::unexpected(std::format("No mod called {} is added.", named));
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

    const std::filesystem::path unpacked = user / PathOf(UnpackedFolder);
    const std::filesystem::path folder = unpacked / PathOf(PrintOf(files));
    std::error_code error;

    if (!IsWhole(folder, files))
    {
        const std::filesystem::path unfinished = Unfinished(folder);

        for (const auto& [path, bytes] : files)
        {
            const std::filesystem::path at = unfinished / PathOf(path);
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
        laid.emplace(GamePathOf(path), folder / PathOf(path));
    }

    return laid;
}
