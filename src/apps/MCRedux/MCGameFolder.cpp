// Built without the precompiled header: macOS's CoreGraphics and MCCore's Win32 stand-ins (MCWin32Defs.h) cannot meet.
#include "MCGameFolder.h"
#include "gui/MCGuiStartup.h"
#include "platform/MCUtf8Path.h"
#include "update/MCContentList.h"
#include "update/MCContentSwap.h"
#include "update/MCContentUpdater.h"
#include "update/MCUpdateDisk.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <expected>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <string_view>
#include <system_error>
#include <utility>

#if defined(__APPLE__)
#include <CoreGraphics/CoreGraphics.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <cwchar>
#include <windows.h>
#endif

namespace
{
    /// <summary>The file in the user folder that remembers the chosen game folder: its path, UTF-8, on one line.</summary>
    constexpr std::string_view RememberedFile = "gamefolder.txt";
    /// <summary>What makes a folder the game's: its data's settings, and the original's program beside them.</summary>
    constexpr std::string_view GameDataFile = "SYSTEM.CFG";
    constexpr std::string_view GameProgramFile = "MCX.EXE";
#if defined(__APPLE__) || defined(__linux__)
    /// <summary>
    /// The game folder the Mac's package puts beside the app (tools/bundle's layout), and on Linux the one in the
    /// player's data folder that the game's download goes into.
    /// </summary>
    constexpr std::string_view InstalledGameFolder = "MechCommander Gold";
#endif
    /// <summary>
    /// The file in the user folder that marks the original's VirtualStore files as carried over: the store's path,
    /// UTF-8, on one line.
    /// </summary>
    constexpr std::string_view CarriedOverFile = "carriedover.txt";
    /// <summary>How deep a chosen folder that isn't an install is searched (a folder of games, a CD, a Wine drive).</summary>
    constexpr int ChosenFolderDepth = 4;
    /// <summary>How deep a Wine drive is searched: Program Files\MicroProse\MCX, where the installer puts it, is 3.</summary>
    constexpr int WineDriveDepth = 4;
    /// <summary>How deep /Applications and ~/Applications are searched: a folder of games in them is 2.</summary>
    constexpr int ApplicationsDepth = 2;
    /// <summary>The most folders one search reads, so a vast folder (a whole disk) can't stall the start.</summary>
    constexpr int MaxFoldersSearched = 5000;
    /// <summary>The copies the question names; the rest are reached with "Other Folder...".</summary>
    constexpr size_t MaxListed = 4;
    /// <summary>How often the folder dialog's answer is looked for (on Windows it comes from another thread).</summary>
    constexpr Uint32 DialogPollMs = 10;
    constexpr std::string_view AppExtension = ".app";
    /// <summary>Where a Wine wrapper keeps its C: drive: Wineskin and Porting Kit, then Kegworks and Sikarugir.</summary>
    constexpr std::array<std::string_view, 2> WrapperDrives = {"Contents/Resources/drive_c",
                                                               "Contents/SharedSupport/prefix/drive_c"};
    /// <summary>
    /// Folders never searched: Windows' own (large), and the user profiles (a Wine profile links the Mac user's
    /// Desktop, Documents and Downloads, which macOS asks the player before letting the app read).
    /// </summary>
    constexpr std::array<std::string_view, 2> SkippedFolders = {"windows", "users"};
#if defined(__linux__)
    /// <summary>
    /// How deep ~/Games is searched: an install in a folder of games in it is 2. The Wine prefixes there are searched on
    /// their own (PrefixFolders).
    /// </summary>
    constexpr int GamesDepth = 2;
    /// <summary>
    /// The folders in the home folder that hold Wine prefixes, a folder each: Lutris's (~/Games), Heroic's (now and
    /// before), Bottles', CrossOver's, winetricks' and PlayOnLinux's, then Steam's for Proton. Bottles and Steam from
    /// Flathub keep theirs under ~/.var/app.
    /// </summary>
    constexpr std::array<std::string_view, 13> PrefixFolders = {
        "Games",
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
    /// <summary>
    /// The folders in the home folder where Lutris keeps a .yml file for each game: ~/.config, or ~/.local/share when
    /// it has no folder in ~/.config, then the same for Lutris from Flathub.
    /// </summary>
    constexpr std::array<std::string_view, 4> LutrisGameFolders = {
        ".config/lutris/games",
        ".local/share/lutris/games",
        ".var/app/net.lutris.Lutris/config/lutris/games",
        ".var/app/net.lutris.Lutris/data/lutris/games",
    };

    /// <summary>How deep the folder of a Lutris game's program is searched: the folders beside the program.</summary>
    constexpr int LutrisExeDepth = 1;
    /// <summary>The most of a Lutris file that is read; its "game" section is near the start.</summary>
    constexpr size_t MaxLutrisFileSize = 256 * 1024;
    /// <summary>The environment variable that asks for the game's folder again when it is set (and not empty).</summary>
    constexpr const char* ChooseVariable = "MCREDUX_CHOOSE_FOLDER";
#endif
    constexpr const char* DialogTitle = "MechCommander Redux";
    constexpr const char* QuitText = "Quit";
    constexpr const char* OtherFolderText = "Other Folder\xE2\x80\xA6";
    constexpr const char* ChooseFolderText = "Choose Folder\xE2\x80\xA6";
    /// <summary>
    /// Port-only (Redux HD): the button that downloads the game into a setup's install (OffersDownload). One word, so it
    /// fits SDL's own Windows box too, every button one fixed width (where Windows' TaskDialog isn't there).
    /// </summary>
    constexpr const char* DownloadText = "Download";
#if defined(_WIN32)
    /// <summary>
    /// Where the original's installer (32-bit, so in the registry's 32-bit view) recorded the game folder: its own
    /// key, which the CD's Mission Editor setup reads, and DirectPlay's entry for lobbies.
    /// </summary>
    constexpr std::array<const wchar_t*, 2> RecordingKeys = {
        L"Software\\FASA Interactive\\MechCommander Expansion",
        L"Software\\Microsoft\\DirectPlay\\Applications\\MechCommander Expansion 1.0"};
    constexpr const wchar_t* RecordedFolderValue = L"Path";
    /// <summary>The folder under the local app data folder where Windows keeps what old programs wrote elsewhere.</summary>
    constexpr std::string_view VirtualStoreFolder = "VirtualStore";
#endif

    /// <summary>The question's buttons other than the listed copies (whose IDs are their indexes).</summary>
    enum : int
    {
        OtherFolderButton = -1,
        QuitButton = -2,
        DownloadButton = -3,
    };

    using MCFileSystem::FromUtf8;
    using MCFileSystem::ToUtf8;

    bool EqualsIgnoringCase(std::string_view a, std::string_view b)
    {
        if (a.size() != b.size())
        {
            return false;
        }

        for (size_t i = 0; i < a.size(); i++)
        {
            if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            {
                return false;
            }
        }

        return true;
    }

    /// <summary>Whether a folder named <paramref name="name"/> is never searched (hidden, or in SkippedFolders).</summary>
    bool IsSkipped(std::string_view name)
    {
        if (name.starts_with('.'))
        {
            return true;
        }

        for (const std::string_view skipped : SkippedFolders)
        {
            if (EqualsIgnoringCase(name, skipped))
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>Whether <paramref name="folder"/> holds a file named <paramref name="name"/>, in any case.</summary>
    bool HasFile(const std::filesystem::path& folder, std::string_view name)
    {
        std::error_code error;

        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        {
            std::error_code typeError;

            if (EqualsIgnoringCase(ToUtf8(it->path().filename()), name) && it->is_regular_file(typeError))
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>A search of folders for installs, with its count of folders read (see MaxFoldersSearched).</summary>
    class MCInstallSearch
    {
    public:
        explicit MCInstallSearch(std::vector<std::filesystem::path>& found) : _Found(found) {}

        /// <summary>Adds the installs in <paramref name="folder"/> and under it, <paramref name="depth"/> down.</summary>
        void Search(const std::filesystem::path& folder, int depth)
        {
            if (_Read >= MaxFoldersSearched)
            {
                return;
            }

            _Read++;

            if (MCGameFolder::IsInstall(folder))
            {
                _Found.push_back(folder);
                return;
            }

            if (depth <= 0)
            {
                return;
            }

            std::vector<std::filesystem::path> subfolders;
            std::error_code error;

            for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
            {
                std::error_code typeError;

                if (it->is_symlink(typeError) || !it->is_directory(typeError))
                {
                    continue;
                }

                subfolders.push_back(it->path());
            }

            if (error)
            {
                SDL_LogVerbose(SDL_LOG_CATEGORY_APPLICATION, "Game search: can't read %s: %s", ToUtf8(folder).c_str(),
                               error.message().c_str());
            }

            std::ranges::sort(subfolders);

            for (const std::filesystem::path& subfolder : subfolders)
            {
                if (IsSkipped(ToUtf8(subfolder.filename())))
                {
                    continue;
                }

                if (EqualsIgnoringCase(ToUtf8(subfolder.extension()), AppExtension))
                {
                    SearchWrapper(subfolder);
                }
                else
                {
                    Search(subfolder, depth - 1);
                }
            }
        }

        /// <summary>Adds the installs on the C: drive of <paramref name="app"/>, when it is a Wine wrapper.</summary>
        void SearchWrapper(const std::filesystem::path& app)
        {
            for (const std::string_view drive : WrapperDrives)
            {
                // In the platform's separators, so a path found inside reads as one built part by part.
                const std::filesystem::path path = app / std::filesystem::path(drive).make_preferred();
                std::error_code error;

                if (std::filesystem::is_directory(path, error) && !std::filesystem::is_symlink(path, error))
                {
                    Search(path, WineDriveDepth);
                }
            }
        }

    private:
        std::vector<std::filesystem::path>& _Found;
        int _Read = 0;
    };

    /// <summary>Writes <paramref name="folder"/>, UTF-8, as the one line of the user folder's file <paramref name="name"/>.</summary>
    /// <returns>Empty, or what went wrong.</returns>
    std::string WritePathFile(const std::filesystem::path& userFolder, std::string_view name,
                              const std::filesystem::path& folder)
    {
        std::error_code error;
        std::filesystem::create_directories(userFolder, error);

        if (error)
        {
            return std::format("Can't make {}: {}", ToUtf8(userFolder), error.message());
        }

        const std::filesystem::path file = userFolder / name;
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << ToUtf8(folder) << '\n';

        if (!out.flush())
        {
            return std::format("Can't write {}", ToUtf8(file));
        }

        return {};
    }

    /// <summary>Adds the installs of <paramref name="more"/> that <paramref name="found"/> lacks, in order.</summary>
    void AddNew(std::vector<std::filesystem::path>& found, const std::vector<std::filesystem::path>& more)
    {
        std::vector<std::filesystem::path> known;

        for (const std::filesystem::path& install : found)
        {
            std::error_code error;
            known.push_back(std::filesystem::weakly_canonical(install, error));
        }

        for (const std::filesystem::path& install : more)
        {
            std::error_code error;
            const std::filesystem::path canonical = std::filesystem::weakly_canonical(install, error);

            if (std::ranges::find(known, canonical) == known.end())
            {
                known.push_back(canonical);
                found.push_back(install);
            }
        }
    }

#if defined(_WIN32)
    /// <summary>The folder recorded under <paramref name="key"/> (its Path), or empty.</summary>
    std::filesystem::path RecordedFolder(const wchar_t* key)
    {
        constexpr DWORD Flags = RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY;
        DWORD size = 0;

        if (RegGetValueW(HKEY_LOCAL_MACHINE, key, RecordedFolderValue, Flags, nullptr, nullptr, &size) != ERROR_SUCCESS)
        {
            return {};
        }

        std::wstring value(size / sizeof(wchar_t), L'\0');

        if (RegGetValueW(HKEY_LOCAL_MACHINE, key, RecordedFolderValue, Flags, nullptr, value.data(), &size) !=
            ERROR_SUCCESS)
        {
            return {};
        }

        value.resize(std::wcslen(value.c_str()));
        return std::filesystem::path(value);
    }
#endif

#if defined(__linux__)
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
    /// The text of a double-quoted YAML string, given from after its opening quote; empty when it doesn't end or has
    /// an escape no path needs. Lutris writes letters outside ASCII as escapes.
    /// </summary>
    std::string UnescapeYaml(std::string_view text)
    {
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

            size_t digits = 0;

            switch (text[i])
            {
                case '"':
                case '\\':
                case '/':
                case ' ':
                {
                    value += text[i];
                    continue;
                }
                case 'x':
                    digits = 2;
                    break;
                case 'u':
                    digits = 4;
                    break;
                case 'U':
                    digits = 8;
                    break;
                default:
                    return {};
            }

            const std::string_view hex = text.substr(i + 1, digits);
            Uint32 letter = 0;
            const auto [end, error] = std::from_chars(hex.data(), hex.data() + hex.size(), letter, 16);

            if (hex.size() != digits || error != std::errc() || end != hex.data() + hex.size())
            {
                return {};
            }

            std::array<char, 4> utf8{};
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
            return std::string(Trim(text.substr(0, text.find(" #"))));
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
        if (line.empty())
        {
            return;
        }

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

    /// <summary>
    /// Reads "exe" and "prefix" in the "game" section of a Lutris game's file. This isn't a YAML parser: it reads the
    /// block style Lutris writes, and what it can't read is left empty.
    /// </summary>
    MCLutrisGame ReadLutrisGame(const std::filesystem::path& file)
    {
        std::string contents(MaxLutrisFileSize, '\0');
        std::ifstream in(file, std::ios::binary);
        in.read(contents.data(), static_cast<std::streamsize>(contents.size()));
        contents.resize(static_cast<size_t>(in.gcount()));

        std::string exe;
        std::string prefix;
        std::string* value = nullptr;
        bool inGame = false;
        size_t keyIndent = 0;

        for (std::string_view rest = contents; !rest.empty();)
        {
            const size_t lineEnd = rest.find('\n');
            const std::string_view line = rest.substr(0, lineEnd);
            rest = lineEnd == std::string_view::npos ? std::string_view() : rest.substr(lineEnd + 1);

            const std::string_view text = Trim(line);
            const size_t indent = line.find_first_not_of(' ');

            if (text.empty() || (value == nullptr && text.starts_with('#')))
            {
                continue;
            }

            if (indent == 0)
            {
                if (inGame)
                {
                    break;
                }

                inGame = Trim(text.substr(0, text.find(" #"))) == "game:";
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
                if (value != nullptr)
                {
                    AppendYamlLine(*value, text);
                }

                continue;
            }

            const size_t colon = text.find(':');
            const std::string_view key = text.substr(0, colon);
            value = key == "exe" ? &exe : key == "prefix" ? &prefix : nullptr;

            if (value != nullptr && colon != std::string_view::npos)
            {
                *value = Trim(text.substr(colon + 1));
            }
        }

        return {YamlText(exe), YamlText(prefix)};
    }

    /// <summary>The path <paramref name="text"/> spells, with a leading ~ standing for the home folder.</summary>
    std::filesystem::path ExpandHome(std::string_view text, const std::filesystem::path& home)
    {
        return text.starts_with("~/") ? home / FromUtf8(text.substr(2)) : FromUtf8(text);
    }

    /// <summary>The entries of <paramref name="folder"/>, sorted; none when it can't be read.</summary>
    std::vector<std::filesystem::path> SortedEntries(const std::filesystem::path& folder)
    {
        std::vector<std::filesystem::path> entries;
        std::error_code error;

        for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        {
            entries.push_back(it->path());
        }

        std::ranges::sort(entries);
        return entries;
    }

    /// <summary>A search of a home folder's places, each searched once however many games or links name it.</summary>
    class MCHomeSearch
    {
    public:
        /// <summary>Adds the installs in <paramref name="folder"/>, unless it was searched as deep before.</summary>
        void Search(const std::filesystem::path& folder, int depth)
        {
            std::error_code error;
            const std::filesystem::path canonical = std::filesystem::canonical(folder, error);

            if (error || !std::filesystem::is_directory(canonical, error))
            {
                return;
            }

            const std::pair place(canonical, depth);

            if (std::ranges::find(_Searched, place) != _Searched.end())
            {
                return;
            }

            _Searched.push_back(place);
            AddNew(Found, MCGameFolder::FindInstalls(folder, depth));
        }

        /// <summary>Adds the installs on the C: drive of the Wine or Proton prefix <paramref name="prefix"/>.</summary>
        void SearchPrefix(const std::filesystem::path& prefix)
        {
            for (const std::string_view drive : PrefixDrives)
            {
                Search(prefix / drive, WineDriveDepth);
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
        std::vector<std::pair<std::filesystem::path, int>> _Searched;
    };
#endif

#if defined(__APPLE__)
    /// <summary>
    /// The app bundle MCRedux runs from, or empty when it isn't in one or runs from a translocated copy (a downloaded
    /// app not yet moved runs from a private read-only folder, so nothing is beside it).
    /// </summary>
    std::filesystem::path AppBundle()
    {
        const char* basePath = SDL_GetBasePath();

        if (basePath == nullptr)
        {
            return {};
        }

        const std::filesystem::path base = FromUtf8(basePath).lexically_normal();

        if (ToUtf8(base).find("/AppTranslocation/") != std::string::npos)
        {
            return {};
        }

        for (std::filesystem::path folder = base; folder.has_relative_path(); folder = folder.parent_path())
        {
            if (EqualsIgnoringCase(ToUtf8(folder.extension()), AppExtension))
            {
                return folder;
            }
        }

        return {};
    }
#endif

    /// <summary>
    /// What the question says, naming the <paramref name="listed"/> copies, and the download when it's offered
    /// (<paramref name="offersDownload"/>) with none.
    /// </summary>
    std::string QuestionText(std::span<const std::filesystem::path> listed, bool offersDownload)
    {
        if (listed.empty() && offersDownload)
        {
            return "MechCommander Redux plays your copy of MechCommander Gold, and couldn't find it.\n\nDownload the "
                   "game, or choose the folder MechCommander Gold is installed in (the one with SYSTEM.CFG and "
                   "MCX.EXE), or a folder that holds it.";
        }

        if (listed.empty())
        {
            return "MechCommander Redux plays your copy of MechCommander Gold, and couldn't find it.\n\nChoose the "
                   "folder MechCommander Gold is installed in (the one with SYSTEM.CFG and MCX.EXE), or a folder "
                   "that holds it.";
        }

        std::string text = "Which copy of MechCommander Gold should MechCommander Redux play?\n";

        for (size_t i = 0; i < listed.size(); i++)
        {
            text += std::format("\n{}. {}", i + 1, ToUtf8(listed[i]));
        }

#if defined(__APPLE__)
        text += "\n\nTo choose again later, hold Option (\xE2\x8C\xA5) while MechCommander Redux opens.";
#elif defined(__linux__)
        text += std::format("\n\nTo choose again later, start MCRedux with {}=1 set.", ChooseVariable);
#endif
        return text;
    }

    /// <summary>
    /// Asks which of <paramref name="listed"/> to play: its index, OtherFolderButton or QuitButton, or DownloadButton
    /// where the download is offered (<paramref name="offersDownload"/>), the default when no copy is listed.
    /// </summary>
    std::expected<int, std::string> AskWhich(std::span<const std::filesystem::path> listed, bool offersDownload)
    {
        std::vector<std::string> labels;
        std::vector<SDL_MessageBoxButtonData> buttons;

        for (size_t i = 0; i < listed.size(); i++)
        {
            labels.push_back(std::format("{}. {}", i + 1, MCGameFolder::Label(listed[i])));
        }

        for (size_t i = 0; i < labels.size(); i++)
        {
            const SDL_MessageBoxButtonFlags flags = i == 0 ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0;
            buttons.push_back({flags, static_cast<int>(i), labels[i].c_str()});
        }

        const bool downloadDefault = listed.empty() && offersDownload;

        if (offersDownload)
        {
            buttons.push_back(
                {downloadDefault ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0u, DownloadButton, DownloadText});
        }

        buttons.push_back({listed.empty() && !downloadDefault ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0u,
                           OtherFolderButton, listed.empty() ? ChooseFolderText : OtherFolderText});
        buttons.push_back({SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, QuitButton, QuitText});

        const std::string text = QuestionText(listed, offersDownload);
        SDL_MessageBoxData box{};
        box.flags = SDL_MESSAGEBOX_INFORMATION;
        box.title = DialogTitle;
        box.message = text.c_str();
        box.numbuttons = static_cast<int>(buttons.size());
        box.buttons = buttons.data();
        int pressed = QuitButton;

        if (!SDL_ShowMessageBox(&box, &pressed))
        {
            return std::unexpected(std::format("Couldn't ask where MechCommander Gold is: {}", SDL_GetError()));
        }

        return pressed;
    }

    /// <summary>The folder dialog's answer, set by its callback (on Windows, from another thread).</summary>
    struct MCFolderAnswer
    {
        std::mutex Lock;
        bool Done = false;
        std::filesystem::path Folder;
        std::string Error;
    };

    void SDLCALL OnFolderChosen(void* userdata, const char* const* files, int /*filter*/)
    {
        auto& answer = *static_cast<MCFolderAnswer*>(userdata);
        const std::scoped_lock lock(answer.Lock);

        if (files == nullptr)
        {
            answer.Error = std::format("The folder dialog failed: {}", SDL_GetError());
        }
        else if (files[0] != nullptr)
        {
            answer.Folder = FromUtf8(files[0]);
        }

        answer.Done = true;
    }

    /// <summary>The folder the player picks in a folder dialog, or empty when they cancel.</summary>
    std::expected<std::filesystem::path, std::string> PickFolder()
    {
        MCFolderAnswer answer;
        const SDL_PropertiesID properties = SDL_CreateProperties();

        if (properties == 0)
        {
            return std::unexpected(std::format("Couldn't open the folder dialog: {}", SDL_GetError()));
        }

        SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_TITLE_STRING, "Locate MechCommander Gold");
        SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_ACCEPT_STRING, "Choose");
        SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFOLDER, OnFolderChosen, &answer, properties);

        for (;;)
        {
            {
                const std::scoped_lock lock(answer.Lock);

                if (answer.Done)
                {
                    break;
                }
            }

            SDL_PumpEvents();
            SDL_Delay(DialogPollMs);
        }

        SDL_DestroyProperties(properties);

        if (!answer.Error.empty())
        {
            return std::unexpected(answer.Error);
        }

        return answer.Folder;
    }

    /// <summary>Says that <paramref name="folder"/> holds no copy of the game.</summary>
    void ReportNoneIn(const std::filesystem::path& folder)
    {
        const std::string text = std::format("There's no MechCommander Gold in {}.\n\nChoose the folder it's installed "
                                             "in: the one with SYSTEM.CFG and MCX.EXE.",
                                             ToUtf8(folder));

        if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, DialogTitle, text.c_str(), nullptr))
        {
            SDL_Log("%s (and no message box: %s)", text.c_str(), SDL_GetError());
        }
    }
}

bool MCGameFolder::HasGameData(const std::filesystem::path& folder)
{
    // An update stopped midway may have set SYSTEM.CFG aside: the folder is still the game's, so the start finishes the
    // swap, or shows the recovery screen.
    if (HasFile(folder, GameDataFile))
    {
        return true;
    }

    // One whose update can't be looked for is taken for the game's too: the start says why it can't play it.
    const auto underWay = MCContentSwap::UnderWay(*MakeDisk(), folder);

    if (!underWay)
    {
        SDL_Log("Updates: %s", underWay.error().c_str());
    }

    return underWay.value_or(true);
}

bool MCGameFolder::IsInstall(const std::filesystem::path& folder)
{
    return HasFile(folder, GameProgramFile) && HasGameData(folder);
}

std::filesystem::path MCGameFolder::ProgramFolder()
{
    // SDL keeps the base path (null when it can't tell).
    const char* basePath = SDL_GetBasePath();

    if (basePath == nullptr)
    {
        return {};
    }

    std::filesystem::path folder = FromUtf8(basePath);

#if defined(__linux__)
    // An AppImage names its file and the folder it is mounted on. The programs it starts inherit both, so they count
    // only when MCRedux itself is in that folder.
    const char* appImage = SDL_getenv("APPIMAGE");
    const char* appDir = SDL_getenv("APPDIR");

    if (appImage != nullptr && *appImage != '\0' && appDir != nullptr && *appDir != '\0')
    {
        std::error_code error;
        const std::filesystem::path mounted = std::filesystem::canonical(FromUtf8(appDir), error);
        const std::filesystem::path inside = folder.lexically_relative(mounted);

        if (!error && !inside.empty() && *inside.begin() != "..")
        {
            return FromUtf8(appImage).parent_path();
        }
    }
#endif

    return folder;
}

std::vector<std::filesystem::path> MCGameFolder::FindInstalls(const std::filesystem::path& root, int depth)
{
    std::vector<std::filesystem::path> found;
    MCInstallSearch search(found);

    if (EqualsIgnoringCase(ToUtf8(root.extension()), AppExtension))
    {
        search.SearchWrapper(root);
    }
    else
    {
        search.Search(root, depth);
    }

    std::ranges::sort(found);
    return found;
}

std::filesystem::path MCGameFolder::InstallFolder()
{
#if defined(__APPLE__)
    const std::filesystem::path bundle = AppBundle();
    return bundle.empty() ? std::filesystem::path() : bundle.parent_path() / InstalledGameFolder;
#elif defined(__linux__)
    // The program's folder may be read only (an AppImage's mount, a system folder), so the game goes beside the saves.
    const std::unique_ptr<char, decltype(&SDL_free)> data(SDL_GetPrefPath(nullptr, "MechCommander Redux"), &SDL_free);
    return data != nullptr ? FromUtf8(data.get()) / InstalledGameFolder : std::filesystem::path();
#else
    const char* basePath = SDL_GetBasePath();
    return basePath != nullptr ? FromUtf8(basePath) : std::filesystem::path();
#endif
}

bool MCGameFolder::OffersDownload(MCUpdateDisk& disk, const std::filesystem::path& install,
                                  const MCProgramSwap::MCSetupOwns& setupOwns)
{
    // Kept (answers or content): the first start's install or the updater's REPAIR gets the game, not this.
    return !install.empty() && !HasGameData(install) &&
           MCContentUpdater::SetupInstallOf(disk, install) != MCContentUpdater::MCSetupInstall::Kept &&
           setupOwns(install);
}

MCGameFolder::MCPlayed MCGameFolder::Played(MCUpdateDisk& disk, const std::filesystem::path& found, bool named,
                                            std::string_view commandLine, const std::filesystem::path& install)
{
    std::error_code error;

    if (!named || !StartsInLobby(commandLine) || install.empty() || std::filesystem::equivalent(install, found, error))
    {
        return {.Game = found};
    }

    if (HasGameData(install))
    {
        SDL_Log("A launcher's match: the install (%s) plays, with the maps and mods of %s", ToUtf8(install).c_str(),
                ToUtf8(found).c_str());
        return {.Game = install, .Launcher = found};
    }

    // An installer's install with no game (its first start never finished, or, port-only (Redux HD), its setup never
    // asked its questions, as 0.9.0's over a deleted folder left it, or its game deleted since: any install the setup
    // made, MCContentUpdater::SetupInstallOf): nothing of it to play, and nothing to write into the launcher's copy,
    // which plays as it is.
    if (MCContentUpdater::SetupInstallOf(disk, install) != MCContentUpdater::MCSetupInstall::None)
    {
        SDL_Log("A launcher's match: the install (%s) has no game yet; %s plays as it is, without updates",
                ToUtf8(install).c_str(), ToUtf8(found).c_str());
        return {.Game = found, .Updates = false};
    }

    return {.Game = found};
}

std::optional<MCGameFolder::MCHdInstall> MCGameFolder::HdInstall(MCUpdateDisk& disk,
                                                                 const std::filesystem::path& gameFolder,
                                                                 const MCInstalled::MCRecord& gameRecord,
                                                                 const std::filesystem::path& install)
{
    std::error_code error;

    if (install.empty() || MCInstalled::Has(gameRecord, gameFolder, MCContentList::HdSet) ||
        std::filesystem::equivalent(install, gameFolder, error))
    {
        return std::nullopt;
    }

    const auto record = MCInstalled::Read(disk, install);

    if (!record)
    {
        SDL_Log("HD: the install's record (%s) can't be read: %s", ToUtf8(install).c_str(), record.error().c_str());
        return std::nullopt;
    }

    if (!MCInstalled::Has(*record, install, MCContentList::HdSet))
    {
        return std::nullopt;
    }

    // Taken only for an install with HD, as opening the lock makes its file in the install's update folder; held
    // before its files are played, so none of its copies begins a swap after this.
    std::unique_ptr<MCUpdateLock> lock = MCUpdateLock::Open(install, MCUpdateLock::GameLock);

    if (lock != nullptr && !lock->TryShared())
    {
        SDL_Log("HD: a copy of the install (%s) is swapping its update in: none borrowed", ToUtf8(install).c_str());
        return std::nullopt;
    }

    if (const auto midway = MCContentSwap::Midway(disk, install); !midway || *midway)
    {
        SDL_Log("HD: the install's files (%s) can't be played now: %s", ToUtf8(install).c_str(),
                midway ? "its update stopped midway, which its next start finishes" : midway.error().c_str());
        return std::nullopt;
    }

    return MCHdInstall{.Folder = install, .Lock = std::move(lock)};
}

std::vector<std::filesystem::path> MCGameFolder::FindInUsualPlaces()
{
    std::vector<std::filesystem::path> found;

#if defined(__APPLE__)
    // Beside the app (in its folder, or a folder or Wine wrapper next to it), then in the Applications folders.
    if (const std::filesystem::path bundle = AppBundle(); !bundle.empty())
    {
        AddNew(found, FindInstalls(bundle.parent_path(), 1));
    }

    AddNew(found, FindInstalls("/Applications", ApplicationsDepth));
    const char* home = SDL_getenv("HOME");

    if (home == nullptr)
    {
        return found;
    }

    const std::filesystem::path homeFolder = FromUtf8(home);
    AddNew(found, FindInstalls(homeFolder / "Applications", ApplicationsDepth));

    // CrossOver's bottles, each a Wine prefix: Bottles/<name>/drive_c.
    const std::filesystem::path bottles = homeFolder / "Library/Application Support/CrossOver/Bottles";
    std::error_code error;

    for (std::filesystem::directory_iterator it(bottles, error), end; !error && it != end; it.increment(error))
    {
        std::error_code typeError;

        if (it->is_directory(typeError) && !it->is_symlink(typeError))
        {
            AddNew(found, FindInstalls(it->path() / "drive_c", WineDriveDepth));
        }
    }
#elif defined(_WIN32)
    for (const wchar_t* key : RecordingKeys)
    {
        if (const std::filesystem::path folder = RecordedFolder(key); !folder.empty() && IsInstall(folder))
        {
            AddNew(found, {folder});
        }
    }
#elif defined(__linux__)
    // Beside MCRedux: the folders next to it (its own is looked in before).
    if (const std::filesystem::path folder = ProgramFolder(); !folder.empty())
    {
        AddNew(found, FindInstalls(folder, 1));
    }

    // The game downloaded into the player's data folder.
    if (const std::filesystem::path install = InstallFolder(); !install.empty() && IsInstall(install))
    {
        AddNew(found, {install});
    }

    if (const char* prefix = SDL_getenv("WINEPREFIX"); prefix != nullptr && *prefix != '\0')
    {
        AddNew(found, FindInstalls(FromUtf8(prefix) / "drive_c", WineDriveDepth));
    }

    if (const char* home = SDL_getenv("HOME"); home != nullptr && *home != '\0')
    {
        AddNew(found, FindInHome(FromUtf8(home)));
    }
#endif

    return found;
}

#if defined(__linux__)
std::vector<std::filesystem::path> MCGameFolder::FindInHome(const std::filesystem::path& home)
{
    MCHomeSearch search;
    search.Search(home / "Games", GamesDepth);
    search.SearchPrefix(home / ".wine");

    for (const std::string_view name : PrefixFolders)
    {
        for (const std::filesystem::path& prefix : SortedEntries(home / name))
        {
            search.SearchPrefix(prefix);
        }
    }

    for (const std::string_view name : LutrisGameFolders)
    {
        for (const std::filesystem::path& file : SortedEntries(home / name))
        {
            std::error_code error;

            if (file.extension() == ".yml" && std::filesystem::is_regular_file(file, error))
            {
                search.SearchLutrisGame(file, home);
            }
        }
    }

    return std::move(search.Found);
}
#endif

std::filesystem::path MCGameFolder::VirtualStore(const std::filesystem::path& folder)
{
#if defined(_WIN32)
    const char* localAppData = SDL_getenv("LOCALAPPDATA");
    const char* systemDrive = SDL_getenv("SystemDrive");

    // Windows redirects only folders on its own drive, and the copy's path leaves the drive out.
    if (localAppData == nullptr || systemDrive == nullptr ||
        !EqualsIgnoringCase(ToUtf8(folder.root_name()), systemDrive))
    {
        return {};
    }

    const std::filesystem::path store = FromUtf8(localAppData) / VirtualStoreFolder / folder.relative_path();
    std::error_code error;
    return std::filesystem::is_directory(store, error) ? store : std::filesystem::path();
#else
    static_cast<void>(folder);
    return {};
#endif
}

std::string MCGameFolder::CarryOver(const std::filesystem::path& store, const std::filesystem::path& userFolder)
{
    std::error_code markError;

    if (std::filesystem::exists(userFolder / CarriedOverFile, markError))
    {
        return {};
    }

    std::string failed;
    std::error_code error;

    for (std::filesystem::recursive_directory_iterator it(store, error), end; !error && it != end; it.increment(error))
    {
        std::error_code fileError;

        if (!it->is_regular_file(fileError))
        {
            continue;
        }

        const std::filesystem::path relative = it->path().lexically_relative(store);
        const std::filesystem::path target = userFolder / relative;

        if (std::filesystem::exists(target, fileError))
        {
            continue;
        }

        std::filesystem::create_directories(target.parent_path(), fileError);

        if (fileError || !std::filesystem::copy_file(it->path(), target, fileError))
        {
            failed += std::format("\n  {}: {}", ToUtf8(relative), fileError.message());
        }
    }

    if (error)
    {
        failed += std::format("\n  {}: {}", ToUtf8(store), error.message());
    }

    // Marked even when something wasn't copied: another try would bring back the saves deleted since.
    if (const std::string marked = WritePathFile(userFolder, CarriedOverFile, store); !marked.empty())
    {
        failed += std::format("\n  {}", marked);
    }

    return failed.empty() ? failed : std::format("Not copied from {}:{}", ToUtf8(store), failed);
}

std::filesystem::path MCGameFolder::Remembered(const std::filesystem::path& userFolder)
{
    std::ifstream in(userFolder / RememberedFile, std::ios::binary);
    std::string line;

    if (!in || !std::getline(in, line))
    {
        return {};
    }

    while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
    {
        line.pop_back();
    }

    return FromUtf8(line);
}

std::string MCGameFolder::Remember(const std::filesystem::path& userFolder, const std::filesystem::path& folder)
{
    return WritePathFile(userFolder, RememberedFile, folder);
}

std::string MCGameFolder::Label(const std::filesystem::path& install)
{
    for (std::filesystem::path folder = install; folder.has_relative_path(); folder = folder.parent_path())
    {
        if (EqualsIgnoringCase(ToUtf8(folder.extension()), AppExtension))
        {
            return ToUtf8(folder.filename());
        }

        const std::filesystem::path parent = folder.parent_path();

        if (parent.filename() == "Bottles" && parent.parent_path().filename() == "CrossOver")
        {
            return std::format("{} bottle", ToUtf8(folder.filename()));
        }
    }

    return ToUtf8(install.filename());
}

bool MCGameFolder::ChoiceRequested()
{
#if defined(__APPLE__)
    return (CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState) & kCGEventFlagMaskAlternate) != 0;
#elif defined(__linux__)
    // Neither X11 nor Wayland tells a program without a window which keys are held.
    const char* choose = SDL_getenv(ChooseVariable);
    return choose != nullptr && *choose != '\0';
#else
    return false;
#endif
}

std::expected<std::filesystem::path, std::string> MCGameFolder::Ask(std::span<const std::filesystem::path> found,
                                                                    MCOptionalRef<const std::filesystem::path> download)
{
    std::vector<std::filesystem::path> listed(found.begin(), found.end());
    listed.resize(std::min(listed.size(), MaxListed));

    for (;;)
    {
        const auto pressed = AskWhich(listed, download.has_value());

        if (!pressed)
        {
            return std::unexpected(pressed.error());
        }

        if (*pressed == QuitButton)
        {
            return std::filesystem::path();
        }

        if (*pressed == DownloadButton && download)
        {
            return download->get();
        }

        if (*pressed >= 0 && static_cast<size_t>(*pressed) < listed.size())
        {
            return listed[static_cast<size_t>(*pressed)];
        }

        const auto picked = PickFolder();

        if (!picked)
        {
            return std::unexpected(picked.error());
        }

        if (picked->empty())
        {
            continue;
        }

        if (HasGameData(*picked))
        {
            return *picked;
        }

        std::vector<std::filesystem::path> inside = FindInstalls(*picked, ChosenFolderDepth);

        if (inside.size() == 1)
        {
            return inside.front();
        }

        if (inside.empty())
        {
            ReportNoneIn(*picked);
            continue;
        }

        inside.resize(std::min(inside.size(), MaxListed));
        listed = std::move(inside);
    }
}
