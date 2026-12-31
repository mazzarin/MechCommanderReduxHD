// Plain C++, built without the precompiled header (MCCore.vcxproj, src/cmake's MC_CORE_NO_PCH): the map editor builds
// it too (MCEditor.vcxproj).

#include "logistics/MCModPackage.h"

#include "lib/MCJsonText.h"
#include "logistics/MCMapPackage.h"
#include "platform/MCSafePath.h"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <ranges>
#include <utility>

using namespace MCModPackage;
using MCMapPackage::BytesOf;
using MCMapPackage::Lowered;
using MCPackedFiles::MCPackedFile;
using MCPackedFiles::MCRoom;
using MCPackedFiles::Shown;

namespace
{
    constexpr char Separator = '/';
    constexpr std::string_view DataFolder = "data/";
    constexpr std::string_view SaveFolder = "data/savegame/";
    constexpr std::string_view ArchiveType = ".fst";
    /// <summary>1998's archives, which every copy of the game has; any other in its folder came with somebody's map or mod.</summary>
    constexpr std::array<std::string_view, 5> GamesArchives = {"art.fst", "misc.fst", "mission.fst", "shapes.fst",
                                                               "terrain.fst"};
    /// <summary>The kinds of loose file the release's own copy has all of: another in the game's folder is a player's.</summary>
    constexpr std::array<std::string_view, 6> ReleasedKinds = {".fit", ".csv", ".abl", ".abi", ".rsp", ".sol"};
    /// <summary>The release's own copy of its data (update/MCReleaseCopy.h), which nothing a player does changes.</summary>

    /// <summary>The format of <see cref="FactsName"/> there is so far.</summary>
    constexpr uint64_t Format = 1;
    constexpr uint64_t MostFactsBytes = 64 << 10;
    constexpr size_t LongestSummary = 400;
    constexpr size_t LongestId = 48;

    constexpr MCPackedFiles::MCWords ZipWords{.NotOne = "It isn't a zip the game can read.",
                                              .TooLarge = "It holds more than a mod can."};
    constexpr MCPackedFiles::MCWords ArchiveWords{.NotOne = "It isn't an archive of the game's.",
                                                  .TooLarge = ZipWords.TooLarge};

    /// <summary>What no mod changes the game with, though many come with some.</summary>
    constexpr std::array<std::string_view, 14> Programs = {".exe", ".dll", ".bat", ".cmd", ".com", ".msi", ".ps1",
                                                           ".vbs", ".js",  ".sh",  ".scr", ".lnk", ".url", ".app"};
    /// <summary>What an author writes beside a mod, for whoever reads it.</summary>
    constexpr std::array<std::string_view, 7> Notes = {".txt", ".md", ".pdf", ".doc", ".docx", ".rtf", ".html"};
    /// <summary>What a computer or a program leaves in folders by itself.</summary>
    constexpr std::array<std::string_view, 3> Litter = {"thumbs.db", "desktop.ini", "__macosx"};
    /// <summary>The types of a saved game: 1998's, whose campaigns' starts have it too, Redux's and its co-op's.</summary>
    constexpr std::array<std::string_view, 3> SaveTypes = {".pkk", ".sav", ".coop"};
    /// <summary>The files a new campaign of the game's starts from: any other there is a map or somebody's save.</summary>
    constexpr std::array<std::string_view, 2> Starts = {"data/savegame/start0.pkk", "data/savegame/xstart0.pkk"};

    std::string TextOf(const std::filesystem::path& path)
    {
        const std::u8string text = path.generic_u8string();
        return {text.begin(), text.end()};
    }

    std::string_view NameOf(std::string_view path)
    {
        return path.substr(path.rfind(Separator) + 1);
    }

    std::string_view TypeOf(std::string_view path)
    {
        const std::string_view name = NameOf(path);
        const size_t dot = name.rfind('.');
        return dot == std::string_view::npos ? std::string_view() : name.substr(dot);
    }

    /// <summary>Calls <paramref name="visit"/> with each plain file under <paramref name="folder"/> and its path from there.</summary>
    /// <returns>Whether all of it could be looked through.</returns>
    template <typename Visits> bool EachFileIn(const std::filesystem::path& folder, Visits&& visit)
    {
        std::error_code error;
        std::filesystem::recursive_directory_iterator at(folder, error);

        for (; !error && at != std::filesystem::recursive_directory_iterator(); at.increment(error))
        {
            // A link may lead anywhere on the computer.
            if (std::error_code ignored; at->is_symlink(ignored))
            {
                at.disable_recursion_pending();
            }
            else if (at->is_regular_file(ignored) && !visit(at->path(), TextOf(at->path().lexically_relative(folder))))
            {
                return false;
            }
        }

        return !error;
    }

    /// <summary>The paths of the files in a mod's folder, and of those whose names the game can't use.</summary>
    struct MCPaths
    {
        std::vector<std::string> Used;
        std::vector<std::string> Unnamed;
    };

    /// <summary>Those of <paramref name="folder"/>; none when it can't be looked through, or holds more than a mod can.</summary>
    std::optional<MCPaths> PathsIn(const std::filesystem::path& folder)
    {
        MCPaths paths;
        const bool isWhole = EachFileIn(folder,
                                        [&paths](const std::filesystem::path&, const std::string& file)
                                        {
                                            const bool isSafe = MCSafePath::Problem(file).empty();
                                            (isSafe ? paths.Used : paths.Unnamed).push_back(file);
                                            return paths.Used.size() + paths.Unnamed.size() <= 2 * MostFiles;
                                        });
        return isWhole ? std::optional(std::move(paths)) : std::nullopt;
    }

    constexpr std::string_view NotLookedThrough =
        "Its folder can't be looked through, or it holds more than a mod can.";

    std::filesystem::path PlaceIn(const std::filesystem::path& folder, const std::string& file)
    {
        return folder / std::u8string(file.begin(), file.end());
    }

    /// <summary>The name of the folder at <paramref name="path"/>, whether or not it ends in a slash.</summary>
    std::string FolderName(const std::filesystem::path& path)
    {
        return TextOf((path.has_filename() ? path : path.parent_path()).filename());
    }

    /// <summary>A mod being gathered: its files as they come, each to its place in the game.</summary>
    class MCGathering
    {
    public:
        explicit MCGathering(const MCModBase& base) : _Base(base) {}

        /// <summary>Whether the file at <paramref name="path"/> in the mod is worth its bytes; told as left out when it should be.</summary>
        bool Wants(std::string_view path)
        {
            const std::string lowered = Lowered(path);
            const std::string_view type = TypeOf(lowered);

            if (IsLitter(lowered))
            {
                return false;
            }

            if (IsProgram(lowered))
            {
                Leave(path, "A mod's programs are never used.");
                return false;
            }

            return lowered.contains(DataFolder) || !std::ranges::contains(Notes, type) ||
                   !_Base.Called(NameOf(lowered)).empty();
        }

        void Add(std::string_view path, std::vector<uint8_t> bytes)
        {
            if (const std::expected<std::string, std::string> place = PlaceOf(Lowered(path));
                place.has_value() && !MCSafePath::Problem(*place).empty())
            {
                // A save couldn't name it.
                Leave(path, std::format("Its path {}.", MCSafePath::Problem(*place)));
            }
            else if (place.has_value())
            {
                Put(path, *place, std::move(bytes), true);
            }
            else
            {
                Leave(path, place.error());
            }
        }

        /// <summary>
        /// Adds the files of the archive at <paramref name="path"/>. They give way to loose ones and to those of the archives
        /// before it by name, as in the game's folder: the caller adds those first.
        /// </summary>
        std::optional<std::string> AddArchive(std::string_view path, std::span<const uint8_t> bytes, MCRoom& room)
        {
            std::expected<std::vector<MCPackedFile>, std::string> files =
                MCPackedFiles::FilesIn(bytes, room, ArchiveWords);

            if (!files.has_value())
            {
                // One too large may have used up the room: nothing more could be told of the mod.
                if (files.error() == ArchiveWords.TooLarge)
                {
                    return files.error();
                }

                Leave(path, files.error());
                return std::nullopt;
            }

            for (MCPackedFile& file : *files)
            {
                const std::string shown = std::format("{} in {}", Shown(file.Path), NameOf(path));

                if (!MCSafePath::Problem(file.Path).empty() || !file.Path.starts_with(DataFolder))
                {
                    Leave(shown, "It isn't one of the game's kinds of file.");
                }
                else
                {
                    Put(shown, file.Path, std::move(file.Bytes), false);
                }
            }

            return std::nullopt;
        }

        /// <summary>Whether a computer or a program left <paramref name="path"/>, in small letters, in the mod by itself.</summary>
        static bool IsLitter(std::string_view path)
        {
            return std::ranges::any_of(std::views::split(path, Separator),
                                       [](const auto part)
                                       {
                                           const std::string_view name(part);
                                           // One that leads out of the mod is told of.
                                           return (name.starts_with('.') && name != "..") ||
                                                  std::ranges::contains(Litter, name);
                                       });
        }

        static bool IsProgram(std::string_view path) { return std::ranges::contains(Programs, TypeOf(path)); }

        void Leave(std::string_view file, std::string_view why)
        {
            _Mod.LeftOut.push_back({.File = Shown(file), .Why = std::string(why)});
        }

        std::expected<MCMod, std::string> Done(MCFacts facts)
        {
            if (_Mod.Files.empty() && _Mod.Same == 0)
            {
                std::string why = "It has none of the game's files in it.";

                for (const MCLeftOut& left : _Mod.LeftOut)
                {
                    why += std::format("\n{}: {}", left.File, left.Why);
                }

                return std::unexpected(std::move(why));
            }

            _Mod.Facts = std::move(facts);
            return std::move(_Mod);
        }

    private:
        /// <summary>The game's path of the mod's file <paramref name="path"/>, in small letters; or why it has none.</summary>
        std::expected<std::string, std::string> PlaceOf(std::string_view path) const
        {
            // From its data folder, wherever that is in the mod.
            for (size_t start = 0; start != std::string_view::npos;)
            {
                if (path.substr(start).starts_with(DataFolder))
                {
                    return std::string(path.substr(start));
                }

                const size_t next = path.find(Separator, start);
                start = next == std::string_view::npos ? next : next + 1;
            }

            // Or from one of the data folder's own: missions/ispur.fit.
            for (size_t start = 0; path.find(Separator, start) != std::string_view::npos;
                 start = path.find(Separator, start) + 1)
            {
                std::string whole = std::format("{}{}", DataFolder, path.substr(start));

                if (_Base.HasFolder(std::string_view(whole).substr(0, whole.rfind(Separator) + 1)))
                {
                    return whole;
                }
            }

            const std::vector<std::string> called = _Base.Called(NameOf(path));

            if (called.size() == 1)
            {
                return called.front();
            }

            return std::unexpected(called.empty()
                                       ? std::string("The game has no file of that name. Put it in the folder of data "
                                                     "that it goes in.")
                                       : std::format("The game has {} files of that name. Put it in the folder of data "
                                                     "that it goes in.",
                                                     called.size()));
        }

        /// <param name="isOver">Whether it takes the place of one there already, or gives way to it.</param>
        void Put(std::string_view shown, const std::string& place, std::vector<uint8_t> bytes, bool isOver)
        {
            if (!isOver && _Placed.contains(place))
            {
                return;
            }

            if (_Placed.contains(place))
            {
                Leave(shown, std::format("The mod has two files for {}.", place));
                return;
            }

            _Placed.insert(place);
            const std::optional<std::vector<uint8_t>> games = _Base.Read(place);

            // Wherever it is: only the campaigns' starts, and what the game has there itself, are no saves of somebody's.
            if (std::ranges::contains(SaveTypes, TypeOf(place)) && !std::ranges::contains(Starts, place) &&
                (place.starts_with(SaveFolder) || !games.has_value()))
            {
                Leave(shown, "A mod's saved games are never used.");
                return;
            }

            if (games == bytes)
            {
                _Mod.Same++;
                return;
            }

            if (place.starts_with(SaveFolder) && !std::ranges::contains(Starts, place))
            {
                Leave(shown, "A map goes in the Maps folder.");
                return;
            }

            _Mod.Files.emplace(place, std::move(bytes));
        }

        const MCModBase& _Base;
        MCMod _Mod;
        std::set<std::string, std::less<>> _Placed;
    };

    bool IsCalledFacts(std::string_view path)
    {
        return Lowered(NameOf(path)) == FactsName;
    }

    /// <summary>
    /// Which of <paramref name="paths"/>, a mod's, is its facts: the one at its top, else the one of the folder that all of
    /// it is in, but for its author's notes. None else: a folder's beside the mod's own files may be another mod's, kept
    /// there.
    /// </summary>
    std::optional<std::string> FactsIn(std::span<const std::string> paths)
    {
        std::vector<std::string> found;
        std::ranges::copy_if(paths, std::back_inserter(found),
                             [](const std::string& path)
                             {
                                 return IsCalledFacts(path) && std::ranges::count(path, Separator) <= 1 &&
                                        !MCGathering::IsLitter(Lowered(path));
                             });
        const auto top = std::ranges::find_if(found, [](const std::string& path) { return !path.contains(Separator); });

        if (top != found.end())
        {
            return *top;
        }

        if (found.size() != 1)
        {
            return std::nullopt;
        }

        const std::string folder = found.front().substr(0, found.front().find(Separator) + 1);
        const bool holdsAll = std::ranges::all_of(paths,
                                                  [&folder](const std::string& path)
                                                  {
                                                      const std::string lowered = Lowered(path);
                                                      return path.starts_with(folder) ||
                                                             MCGathering::IsLitter(lowered) ||
                                                             std::ranges::contains(Notes, TypeOf(lowered));
                                                  });
        return holdsAll ? std::optional(found.front()) : std::nullopt;
    }

    /// <summary>What <paramref name="text"/>, a mod.json's, says, over what's in <paramref name="facts"/>; or what's wrong.</summary>
    std::expected<MCFacts, std::string> FactsOf(std::string_view text, MCFacts facts)
    {
        const std::expected<MCJsonNode, MCTextMistake> read = MCJsonText::Read(text);

        if (!read.has_value())
        {
            return std::unexpected(std::format("Line {}: {}", read.error().At.Line, read.error().What));
        }

        const MCOrderedJson& json = read->Value;

        if (!json.is_object())
        {
            return std::unexpected("It isn't a list of a mod's facts.");
        }

        const auto wrong = [](std::string_view name)
        { return std::unexpected(std::format("Its \"{}\" is wrong.", name)); };
        const auto takeText = [&json](std::string_view name, std::string& to)
        {
            const auto found = json.find(name);

            if (found != json.end() && found->is_string())
            {
                to = found->get<std::string>();
            }

            return found == json.end() || found->is_string();
        };

        const auto isId = [](std::string_view id)
        {
            return id.size() <= LongestId &&
                   std::ranges::all_of(id, [](char c)
                                       { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
        };

        if (const auto format = json.find("format"); format == json.end() || !format->is_number_unsigned())
        {
            return wrong("format");
        }
        else if (format->get<uint64_t>() > Format)
        {
            return std::unexpected("It needs a newer version of the game.");
        }

        if (!takeText("id", facts.Id) || !isId(facts.Id))
        {
            return wrong("id");
        }

        if (!takeText("name", facts.Name) || !MCMapPackage::IsName(facts.Name))
        {
            return wrong("name");
        }

        if (!takeText("version", facts.Version) || (!facts.Version.empty() && !MCMapPackage::IsVersion(facts.Version)))
        {
            return wrong("version");
        }

        if (!takeText("summary", facts.Summary) || facts.Summary.size() > LongestSummary ||
            std::ranges::any_of(facts.Summary, [](char c) { return static_cast<unsigned char>(c) < ' '; }))
        {
            return wrong("summary");
        }

        if (const auto authors = json.find("authors"); authors != json.end())
        {
            if (!authors->is_array() || authors->size() > MostAuthors ||
                !std::ranges::all_of(*authors, [](const MCOrderedJson& author)
                                     { return author.is_string() && MCMapPackage::IsName(author.get<std::string>()); }))
            {
                return wrong("authors");
            }

            facts.Authors = authors->get<std::vector<std::string>>();
        }

        return facts;
    }

    /// <summary>A new id for a mod called <paramref name="name"/>: its letters and digits, and a number no other has.</summary>
    std::string NewId(std::string_view name)
    {
        std::string word;

        for (const char letter : Lowered(name))
        {
            const bool isKept = (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9');

            if (isKept || (!word.empty() && !word.ends_with('-')))
            {
                word += isKept ? letter : '-';
            }
        }

        word.resize(word.ends_with('-') ? word.size() - 1 : word.size());
        return MCMapPackage::NewId(word.empty() ? "mod" : word);
    }

    /// <summary>A mod's files wherever they are: by their paths in it, each read when it's asked for.</summary>
    struct MCSource
    {
        std::vector<std::string> Paths;
        std::function<uint64_t(const std::string&)> SizeOf;
        std::function<std::optional<std::vector<uint8_t>>(const std::string&, uint64_t)> Read;
    };

    std::expected<MCMod, std::string> Gather(MCSource source, std::string_view name, const MCModBase& base,
                                             std::vector<std::string> unnamed)
    {
        MCGathering mod(base);
        MCFacts facts{.Name = MCMapPackage::IsName(name) ? std::string(name) : std::string("A mod")};
        MCRoom room{.Files = MostFiles, .Bytes = MostBytes};
        std::vector<std::string> archives;
        std::ranges::sort(source.Paths, {}, [](const std::string& path) { return MCSafePath::Folded(path); });
        const std::optional<std::string> itsFacts = FactsIn(source.Paths);

        for (const std::string& path : unnamed)
        {
            if (!MCGathering::IsLitter(Lowered(path)))
            {
                mod.Leave(path, "The game can't use a file of that name.");
            }
        }

        for (const std::string& path : source.Paths)
        {
            const bool isFacts = path == itsFacts;

            if (!isFacts && !mod.Wants(path))
            {
                continue;
            }

            if (!isFacts && IsCalledFacts(path))
            {
                mod.Leave(path, std::format("A mod has one {}, at its top.", FactsName));
                continue;
            }

            const uint64_t size = source.SizeOf(path);

            if (room.Files == 0 || size > room.Bytes)
            {
                return std::unexpected(std::string(ZipWords.TooLarge));
            }

            room.Files--;
            room.Bytes -= size;

            if (Lowered(TypeOf(path)) == ArchiveType)
            {
                archives.push_back(path);
                continue;
            }

            std::optional<std::vector<uint8_t>> bytes = source.Read(path, isFacts ? MostFactsBytes : size);

            if (!bytes.has_value())
            {
                return std::unexpected(std::format("Its {} can't be read.", Shown(path)));
            }

            if (!isFacts)
            {
                mod.Add(path, std::move(*bytes));
                continue;
            }

            std::expected<MCFacts, std::string> said =
                FactsOf({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, facts);

            if (said.has_value())
            {
                facts = std::move(*said);
            }
            else
            {
                mod.Leave(path, said.error());
            }
        }

        // By their names, wherever they are in the mod: the game's order in its own folder.
        std::ranges::stable_sort(archives, {},
                                 [](const std::string& path) { return MCSafePath::Folded(NameOf(path)); });

        for (const std::string& path : archives)
        {
            const std::optional<std::vector<uint8_t>> bytes = source.Read(path, source.SizeOf(path));

            if (!bytes.has_value())
            {
                return std::unexpected(std::format("Its {} can't be read.", Shown(path)));
            }

            if (std::optional<std::string> mistake = mod.AddArchive(path, *bytes, room); mistake.has_value())
            {
                return std::unexpected(std::move(*mistake));
            }
        }

        return mod.Done(std::move(facts));
    }
}

std::expected<MCModBase, std::string> MCModBase::Open(const std::filesystem::path& game)
{
    MCModBase base;
    std::error_code error;
    const std::filesystem::path release = game / MCModPackage::ReleaseFolder;
    // The release's own copy first: a mod put in the game's folder the old way isn't the game's.
    const std::array<std::filesystem::path, 2> folders = {release, game};
    std::map<std::string, std::filesystem::path> archives;
    const bool hasRelease = std::filesystem::is_directory(release, error);

    for (const std::filesystem::path& folder : folders)
    {
        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(folder, error))
        {
            const std::string name = Lowered(TextOf(entry.path().filename()));

            if (std::ranges::contains(GamesArchives, name))
            {
                archives.emplace(name, entry.path());
            }
            else if (name + Separator == DataFolder && entry.is_directory(error))
            {
                EachFileIn(entry.path(),
                           [&base, isPlayers = hasRelease && folder == game](const std::filesystem::path& file,
                                                                             const std::string& path)
                           {
                               const std::string kind = Lowered(TextOf(file.extension()));

                               if (!isPlayers || !std::ranges::contains(ReleasedKinds, kind))
                               {
                                   base._Loose.emplace(std::format("{}{}", DataFolder, Lowered(path)), file);
                               }

                               return true;
                           });
            }
        }
    }

    for (const auto& [name, path] : archives)
    {
        std::optional<MCPackedFiles::MCArchive> archive = MCPackedFiles::MCArchive::Open(path);

        if (!archive.has_value())
        {
            return std::unexpected(std::format("The game's {} can't be read.", TextOf(path.filename())));
        }

        base._Archives.push_back(std::move(*archive));
    }

    if (base._Archives.size() != GamesArchives.size())
    {
        return std::unexpected(std::format("{} isn't the game's folder.", TextOf(game)));
    }

    base.Index();
    return base;
}

MCModBase MCModBase::With(std::map<std::string, std::vector<uint8_t>, std::less<>> files) const
{
    MCModBase base = *this;

    for (auto& [path, bytes] : files)
    {
        base._Held.insert_or_assign(path, std::move(bytes));
    }

    base.Index();
    return base;
}

void MCModBase::Index()
{
    _ByName.clear();
    std::ranges::copy(std::views::keys(_Held), std::inserter(_Paths, _Paths.end()));
    std::ranges::copy(std::views::keys(_Loose), std::inserter(_Paths, _Paths.end()));

    for (const MCPackedFiles::MCArchive& archive : _Archives)
    {
        std::ranges::copy(std::views::keys(archive.Files()), std::inserter(_Paths, _Paths.end()));
    }

    for (const std::string& path : _Paths)
    {
        _ByName.emplace(NameOf(path), path);
        _Folders.insert(path.substr(0, path.rfind(Separator) + 1));
    }
}

std::optional<std::vector<uint8_t>> MCModBase::Read(std::string_view path) const
{
    if (const auto held = _Held.find(path); held != _Held.end())
    {
        return held->second;
    }

    // The archives before what's loose: a loose file over an archived one is a mod's.
    for (const MCPackedFiles::MCArchive& archive : _Archives)
    {
        if (archive.Files().contains(path))
        {
            return archive.Read(path);
        }
    }

    const auto loose = _Loose.find(path);
    return loose == _Loose.end() ? std::nullopt : BytesOf(loose->second, MCModPackage::MostBytes);
}

std::vector<std::string> MCModBase::Called(std::string_view name) const
{
    std::vector<std::string> paths;
    const auto [first, last] = _ByName.equal_range(name);
    std::ranges::copy(std::ranges::subrange(first, last) | std::views::values, std::back_inserter(paths));
    return paths;
}

std::expected<MCMod, std::string> MCModPackage::FromZip(std::span<const uint8_t> bytes, std::string_view name,
                                                        const MCModBase& base)
{
    // Its files, and the folders some programs give entries of their own.
    constexpr uint32_t MostEntries = 2 * MostFiles;
    MCPackedFiles::MCZipIn zip(bytes, MostEntries, ZipWords);
    std::vector<std::string> unnamed;

    if (std::optional<std::string> mistake = zip.Look(unnamed); mistake.has_value())
    {
        return std::unexpected(std::move(*mistake));
    }

    return Gather({.Paths = zip.Names(),
                   .SizeOf = [&zip](const std::string& path) { return zip.SizeOf(path); },
                   .Read = [&zip](const std::string& path, uint64_t most) { return zip.Unpack(path, most); }},
                  name, base, std::move(unnamed));
}

std::expected<MCMod, std::string> MCModPackage::Read(const std::filesystem::path& path, const MCModBase& base)
{
    std::error_code error;

    if (!std::filesystem::is_directory(path, error))
    {
        if (!std::filesystem::exists(path, error))
        {
            return std::unexpected("There's no such file.");
        }

        const std::optional<std::vector<uint8_t>> bytes = BytesOf(path, MostBytes);
        return bytes.has_value() ? FromZip(*bytes, TextOf(path.stem()), base)
                                 : std::unexpected("It can't be read, or it's too large.");
    }

    std::optional<MCPaths> paths = PathsIn(path);

    if (!paths.has_value())
    {
        return std::unexpected(std::string(NotLookedThrough));
    }

    const auto placeOf = [&path](const std::string& file) { return PlaceIn(path, file); };
    return Gather({.Paths = std::move(paths->Used),
                   .SizeOf =
                       [placeOf](const std::string& file)
                   {
                       std::error_code failed;
                       const uintmax_t size = std::filesystem::file_size(placeOf(file), failed);
                       return failed ? 0 : static_cast<uint64_t>(size);
                   },
                   .Read = [placeOf](const std::string& file, uint64_t most) { return BytesOf(placeOf(file), most); }},
                  FolderName(path), base, std::move(paths->Unnamed));
}

std::string MCModPackage::FactsText(const MCFacts& facts)
{
    constexpr int32_t Indent = 2;
    return MCOrderedJson({{"format", Format},
                          {"id", facts.Id},
                          {"name", facts.Name},
                          {"version", facts.Version},
                          {"authors", facts.Authors},
                          {"summary", facts.Summary}})
               .dump(Indent, ' ', false, MCOrderedJson::error_handler_t::replace) +
           "\n";
}

std::expected<MCPacked, std::string> MCModPackage::Pack(const std::filesystem::path& folder, const std::string& version,
                                                        const std::vector<std::string>& authors, const MCModBase& base)
{
    std::expected<MCMod, std::string> mod = Read(folder, base);
    std::optional<MCPaths> paths = PathsIn(folder);

    if (!mod.has_value() || !paths.has_value())
    {
        return std::unexpected(mod.has_value() ? std::string(NotLookedThrough) : mod.error());
    }

    MCPacked packed;
    std::vector<MCPackedFile> files;
    std::ranges::sort(paths->Used);

    const std::optional<std::string> itsFacts = FactsIn(paths->Used);

    if (!itsFacts.has_value())
    {
        packed.Facts = FactsText({.Id = NewId(mod->Facts.Name),
                                  .Name = mod->Facts.Name,
                                  .Version = version,
                                  .Authors = authors,
                                  .Summary = {}});
        files.push_back({.Path = std::string(FactsName), .Bytes = {packed.Facts.begin(), packed.Facts.end()}});
    }

    for (const std::string& path : paths->Used)
    {
        // The author's own saved games are nobody else's: any file of theirs that the game leaves out.
        const bool isSave = std::ranges::contains(SaveTypes, TypeOf(Lowered(path))) &&
                            std::ranges::contains(mod->LeftOut, Shown(path), &MCLeftOut::File);

        if (MCGathering::IsLitter(Lowered(path)) || MCGathering::IsProgram(Lowered(path)) || isSave)
        {
            continue;
        }

        std::optional<std::vector<uint8_t>> bytes = BytesOf(PlaceIn(folder, path), MostBytes);

        if (!bytes.has_value())
        {
            return std::unexpected(std::format("Its {} can't be read.", Shown(path)));
        }

        files.push_back({.Path = path, .Bytes = std::move(*bytes)});
    }

    std::optional<std::vector<uint8_t>> zip = MCPackedFiles::ZipOf(files);

    if (!zip.has_value())
    {
        return std::unexpected(std::string(MCPackedFiles::NoMemory));
    }

    // As much as the game reads of one.
    if (zip->size() > MostBytes)
    {
        return std::unexpected(std::string(ZipWords.TooLarge));
    }

    std::expected<MCMod, std::string> back = FromZip(*zip, mod->Facts.Name, base);

    if (!back.has_value())
    {
        return std::unexpected(back.error());
    }

    // A mod plays without its facts; its author wants them right before it's sent.
    if (const auto wrong =
            std::ranges::find(back->LeftOut, Shown(itsFacts.value_or(std::string(FactsName))), &MCLeftOut::File);
        wrong != back->LeftOut.end())
    {
        return std::unexpected(std::format("Its {} can't be used. {}", FactsName, wrong->Why));
    }

    if (back->Files != mod->Files)
    {
        return std::unexpected("Its folder changed while it was packed. Pack it again.");
    }

    packed.Zip = std::move(*zip);
    packed.Files = files.size();
    packed.Mod = std::move(*back);
    // What only the folder has, its programs, is told too.
    packed.Mod.LeftOut = std::move(mod->LeftOut);
    return packed;
}
