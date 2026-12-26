// Built without the precompiled header, as MCGameFolder.cpp is.
// From Lukas-tek-no-logic's Linux build, pull request 7.
#include "MCHomeSearch.h"
#include "lib/MCOptionalRef.h"
#include "platform/MCUtf8Path.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace
{
    using MCFileSystem::FromUtf8;
    using MCFileSystem::ToUtf8;

    /// <summary>
    /// Where games are kept in the home folder, and how deep it's searched: an install in a folder of games in it is 2.
    /// The Wine prefixes there are searched on their own (<see cref="PrefixFolders"/>).
    /// </summary>
    constexpr std::string_view GamesFolder = "Games";
    constexpr int GamesDepth = 2;
    /// <summary>Wine's own prefix.</summary>
    constexpr std::string_view WinePrefix = ".wine";
    /// <summary>
    /// The folders in the home folder that hold Wine prefixes, a folder each: Lutris's (~/Games), Heroic's (now and
    /// before), Bottles', CrossOver's, winetricks' and PlayOnLinux's, then Steam's for Proton. Bottles and Steam from
    /// Flathub keep theirs under ~/.var/app.
    /// </summary>
    constexpr std::array<std::string_view, 13> PrefixFolders = {
        GamesFolder,
        "Games/Heroic/Prefixes/default",
        "Games/Heroic/Prefixes",
        ".local/share/bottles/bottles",
        ".var/app/com.usebottles.bottles/data/bottles/bottles",
        ".cxoffice",
        ".local/share/wineprefixes",
        ".PlayOnLinux/wineprefix",
        ".steam/steam/steamapps/compatdata",
        ".steam/root/steamapps/compatdata",
        ".local/share/Steam/steamapps/compatdata",
        ".var/app/com.valvesoftware.Steam/.local/share/Steam/steamapps/compatdata",
        ".var/app/com.valvesoftware.Steam/.steam/steam/steamapps/compatdata",
    };

    /// <summary>Where a prefix keeps its C: drive: Wine, and Proton (in the game's folder in compatdata).</summary>
    constexpr std::array<std::string_view, 2> PrefixDrives = {"drive_c", "pfx/drive_c"};
    /// <summary>The folder in a prefix of Wine's links to its drives, never searched: z: is the whole disk.</summary>
    constexpr std::string_view DriveLinksFolder = "dosdevices";
    /// <summary>
    /// The folders in the home folder where Lutris keeps a file for each game: ~/.config, or ~/.local/share when it has
    /// no folder in ~/.config, then the same for Lutris from Flathub.
    /// </summary>
    constexpr std::array<std::string_view, 4> LutrisGameFolders = {
        ".config/lutris/games",
        ".local/share/lutris/games",
        ".var/app/net.lutris.Lutris/config/lutris/games",
        ".var/app/net.lutris.Lutris/data/lutris/games",
    };

    constexpr std::string_view LutrisExtension = ".yml";
    /// <summary>How deep the folder of a Lutris game's program is searched: the folders beside the program.</summary>
    constexpr int LutrisExeDepth = 1;
    /// <summary>The most of a Lutris file that is read; its "game" section is near the start.</summary>
    constexpr size_t MaxLutrisFileSize = 256 * 1024;

    /// <summary>What begins a comment after a YAML value.</summary>
    constexpr std::string_view YamlComment = " #";

    /// <summary>What a Lutris game's file says of where the game is; empty where it says nothing.</summary>
    struct MCLutrisGame
    {
        /// <summary>The program it starts, which may be relative to the prefix.</summary>
        std::string Exe;
        /// <summary>Its Wine prefix.</summary>
        std::string Prefix;
    };

    /// <summary><paramref name="text"/> without the spaces, tabs and carriage returns around it.</summary>
    std::string_view Trim(std::string_view text)
    {
        constexpr std::string_view Blanks = " \t\r";
        const size_t first = text.find_first_not_of(Blanks);

        if (first == std::string_view::npos)
        {
            return {};
        }

        return text.substr(first, text.find_last_not_of(Blanks) - first + 1);
    }

    /// <summary>
    /// How many hexadecimal digits follow the escape <paramref name="letter"/> in a double-quoted YAML string, or none
    /// when it isn't a character's number.
    /// </summary>
    size_t EscapeDigits(char letter)
    {
        switch (letter)
        {
            case 'x':
                return 2;
            case 'u':
                return 4;
            case 'U':
                return 8;
            default:
                return 0;
        }
    }

    /// <summary>
    /// The text of a double-quoted YAML string, given from after its opening quote; empty when it doesn't end or has
    /// an escape no path needs. Lutris writes letters outside ASCII as escapes.
    /// </summary>
    std::string UnescapeYaml(std::string_view text)
    {
        constexpr std::string_view Itself = "\"\\/ ";
        constexpr int Hexadecimal = 16;
        // UTF-8's longest character.
        constexpr size_t MostBytes = 4;
        std::string value;

        for (size_t i = 0; i < text.size(); i++)
        {
            if (text[i] == '"')
            {
                return value;
            }

            if (text[i] != '\\')
            {
                value += text[i];
                continue;
            }

            if (++i >= text.size())
            {
                break;
            }

            if (Itself.contains(text[i]))
            {
                value += text[i];
                continue;
            }

            const size_t digits = EscapeDigits(text[i]);
            const std::string_view hex = text.substr(i + 1, digits);
            uint32_t letter = 0;
            const auto [end, error] = std::from_chars(hex.data(), hex.data() + hex.size(), letter, Hexadecimal);

            // (A zero would end the path early.)
            if (digits == 0 || hex.size() != digits || error != std::errc() || end != hex.data() + hex.size() ||
                letter == 0)
            {
                return {};
            }

            std::array<char, MostBytes> utf8{};
            value.append(utf8.data(), SDL_UCS4ToUTF8(letter, utf8.data()));
            i += digits;
        }

        return {};
    }

    /// <summary>The text of a YAML string on one line: plain, or in single or double quotes.</summary>
    std::string YamlText(std::string_view text)
    {
        if (text.starts_with('"'))
        {
            return UnescapeYaml(text.substr(1));
        }

        if (!text.starts_with('\''))
        {
            return std::string(Trim(text.substr(0, text.find(YamlComment))));
        }

        std::string value;

        for (size_t i = 1; i < text.size(); i++)
        {
            if (text[i] == '\'')
            {
                // Two are a quote in the text; one ends it.
                if (i + 1 >= text.size() || text[i + 1] != '\'')
                {
                    return value;
                }

                i++;
            }

            value += text[i];
        }

        return {};
    }

    /// <summary>
    /// Adds <paramref name="line"/>, the next line of a YAML string, to <paramref name="text"/>. Lutris breaks long
    /// strings at a space, which the break stands for; in double quotes a backslash at the end joins the lines.
    /// </summary>
    void AppendYamlLine(std::string& text, std::string_view line)
    {
        const size_t last = text.find_last_not_of('\\');
        const size_t backslashes = text.size() - (last == std::string::npos ? 0 : last + 1);

        if (text.starts_with('"') && backslashes % 2 == 1)
        {
            text.pop_back();
        }
        else if (!text.empty())
        {
            text += ' ';
        }

        text += line;
    }

    /// <summary>The start of <paramref name="file"/>, as much as is read of a Lutris game's; empty when it can't be read.</summary>
    std::string ReadStart(const std::filesystem::path& file)
    {
        std::string contents(MaxLutrisFileSize, '\0');
        std::ifstream in(file, std::ios::binary);

        if (!in)
        {
            SDL_Log("Game search: Lutris's %s can't be read", ToUtf8(file).c_str());
            return {};
        }

        in.read(contents.data(), static_cast<std::streamsize>(contents.size()));
        contents.resize(static_cast<size_t>(in.gcount()));
        return contents;
    }

    /// <summary>
    /// Reads "exe" and "prefix" in the "game" section of a Lutris game's file. This isn't a YAML parser: it reads the
    /// block style Lutris writes, and what it can't read is left empty.
    /// </summary>
    MCLutrisGame ReadLutrisGame(const std::filesystem::path& file)
    {
        const std::string contents = ReadStart(file);
        std::string exe;
        std::string prefix;
        // The one of the two whose lines are read.
        MCOptionalRef<std::string> value;
        bool inGame = false;
        size_t keyIndent = 0;

        for (std::string_view rest = contents; !rest.empty();)
        {
            const size_t lineEnd = rest.find('\n');
            const std::string_view line = rest.substr(0, lineEnd);
            rest = lineEnd == std::string_view::npos ? std::string_view() : rest.substr(lineEnd + 1);

            const std::string_view text = Trim(line);
            const size_t indent = line.find_first_not_of(' ');

            if (text.empty() || (!value && text.starts_with('#')))
            {
                continue;
            }

            if (indent == 0)
            {
                if (inGame)
                {
                    break;
                }

                inGame = Trim(text.substr(0, text.find(YamlComment))) == "game:";
                continue;
            }

            if (!inGame)
            {
                continue;
            }

            // The section's first key sets the indent of all; a line further in belongs to the key before it.
            if (keyIndent == 0)
            {
                keyIndent = indent;
            }

            if (indent > keyIndent)
            {
                if (value)
                {
                    AppendYamlLine(value->get(), text);
                }

                continue;
            }

            const size_t colon = text.find(':');
            const std::string_view key = text.substr(0, colon);
            value.reset();

            if (colon != std::string_view::npos && (key == "exe" || key == "prefix"))
            {
                value = key == "exe" ? exe : prefix;
                value->get() = Trim(text.substr(colon + 1));
            }
        }

        return {.Exe = YamlText(exe), .Prefix = YamlText(prefix)};
    }

    /// <summary>The path <paramref name="text"/> spells, with a leading ~ standing for the home folder.</summary>
    std::filesystem::path ExpandHome(std::string_view text, const std::filesystem::path& home)
    {
        constexpr std::string_view InHome = "~/";
        return text.starts_with(InHome) ? home / FromUtf8(text.substr(InHome.size())) : FromUtf8(text);
    }

    /// <summary>
    /// The entries of <paramref name="folder"/>, sorted; none when there's no such folder, it can't be read, or <paramref
    /// name="allowance"/> has run out.
    /// </summary>
    std::vector<std::filesystem::path> SortedEntries(const std::filesystem::path& folder,
                                                     MCGameFolder::MCSearchAllowance& allowance)
    {
        std::vector<std::filesystem::path> entries;

        if (allowance.RanOut())
        {
            return entries;
        }

        std::error_code error;

        // Most of the places aren't there: each is another program's.
        if (const bool there = std::filesystem::exists(folder, error); (!there && !error) || !allowance.Take())
        {
            return entries;
        }

        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        {
            entries.push_back(it->path());
        }

        if (error)
        {
            SDL_Log("Game search: can't read %s: %s", ToUtf8(folder).c_str(), error.message().c_str());
        }

        std::ranges::sort(entries);
        return entries;
    }

    /// <summary>A search of a home folder's places, each searched once however many games or links name it.</summary>
    class MCSearch
    {
    public:
        explicit MCSearch(MCGameFolder::MCSearchAllowance& allowance) : _Allowance(allowance) {}

        /// <summary>
        /// Adds the installs in <paramref name="folder"/>, unless it was searched as deep before, is named through one of
        /// Wine's drive links, or the allowance has run out: then the disk isn't asked about it at all.
        /// </summary>
        void Search(const std::filesystem::path& folder, int depth)
        {
            if (_Allowance.RanOut())
            {
                return;
            }

            if (std::any_of(folder.begin(), folder.end(),
                            [](const std::filesystem::path& part) { return part == DriveLinksFolder; }))
            {
                return;
            }

            std::error_code error;
            const std::filesystem::path canonical = std::filesystem::canonical(folder, error);

            // (A place that isn't there isn't an error: most aren't.)
            if (error || !std::filesystem::is_directory(canonical, error))
            {
                return;
            }

            const std::pair place(canonical, depth);

            if (std::ranges::contains(_Searched, place))
            {
                return;
            }

            _Searched.push_back(place);
            MCGameFolder::AddNew(Found, MCGameFolder::FindInstalls(folder, depth, _Allowance));
        }

        /// <summary>Adds the installs on the C: drive of the Wine or Proton prefix <paramref name="prefix"/>.</summary>
        void SearchPrefix(const std::filesystem::path& prefix)
        {
            for (const std::string_view drive : PrefixDrives)
            {
                Search(prefix / drive, MCGameFolder::WineDriveDepth);
            }
        }

        /// <summary>
        /// Adds the installs where the Lutris game of <paramref name="file"/> is: its program's folder, which can be
        /// anywhere, and its prefix.
        /// </summary>
        void SearchLutrisGame(const std::filesystem::path& file, const std::filesystem::path& home)
        {
            const MCLutrisGame game = ReadLutrisGame(file);
            const std::filesystem::path prefix = ExpandHome(game.Prefix, home);
            const std::filesystem::path exe = ExpandHome(game.Exe, home);

            // An absolute exe replaces the prefix here. Nothing is looked for relative to the current folder.
            if (const std::filesystem::path program = prefix / exe; !exe.empty() && program.is_absolute())
            {
                Search(program.parent_path(), LutrisExeDepth);
            }

            if (prefix.is_absolute())
            {
                SearchPrefix(prefix);
            }
        }

        std::vector<std::filesystem::path> Found;

    private:
        MCGameFolder::MCSearchAllowance& _Allowance;
        std::vector<std::pair<std::filesystem::path, int>> _Searched;
    };
}

std::vector<std::filesystem::path> MCHomeSearch::Find(const std::filesystem::path& home,
                                                      MCGameFolder::MCSearchAllowance& allowance)
{
    MCSearch search(allowance);
    search.Search(home / GamesFolder, GamesDepth);
    search.SearchPrefix(home / WinePrefix);

    for (const std::string_view name : PrefixFolders)
    {
        for (const std::filesystem::path& prefix : SortedEntries(home / name, allowance))
        {
            search.SearchPrefix(prefix);
        }
    }

    for (const std::string_view name : LutrisGameFolders)
    {
        for (const std::filesystem::path& file : SortedEntries(home / name, allowance))
        {
            // (Nothing more is read once the allowance has run out: a file's game couldn't be searched for.)
            if (allowance.RanOut())
            {
                break;
            }

            std::error_code error;

            if (file.extension() == LutrisExtension && std::filesystem::is_regular_file(file, error))
            {
                search.SearchLutrisGame(file, home);
            }
        }
    }

    return std::move(search.Found);
}

std::vector<std::filesystem::path> MCHomeSearch::FindInPrefix(const std::filesystem::path& prefix,
                                                              MCGameFolder::MCSearchAllowance& allowance)
{
    MCSearch search(allowance);
    search.SearchPrefix(prefix);
    return std::move(search.Found);
}
