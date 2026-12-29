// Built without the precompiled header: macOS's CoreGraphics and MCCore's Win32 stand-ins (MCWin32Defs.h) cannot meet.
#include "MCGameFolder.h"
#ifdef __linux__
#include "MCAppImage.h"
#include "MCHomeSearch.h"
#endif
#include "MCEditorApp.h"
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
#include <expected>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <string_view>
#include <system_error>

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
#if !defined(_WIN32)
    /// <summary>
    /// The game folder the Mac's package puts beside the app (tools/bundle's layout), and Linux's download in the player's
    /// own folder.
    /// </summary>
    constexpr std::string_view InstalledGameFolder = "MechCommander Gold";
#endif
#if defined(__linux__)
    /// <summary>The environment variable that asks for the game's folder again when it's set (and not empty).</summary>
    constexpr const char* ChooseVariable = "MCREDUX_CHOOSE_FOLDER";
#endif
    /// <summary>
    /// The file in the user folder that marks the original's VirtualStore files as carried over: the store's path,
    /// UTF-8, on one line.
    /// </summary>
    constexpr std::string_view CarriedOverFile = "carriedover.txt";
    /// <summary>How deep a chosen folder that isn't an install is searched (a folder of games, a CD, a Wine drive).</summary>
    constexpr int ChosenFolderDepth = 4;
    /// <summary>How deep /Applications and ~/Applications are searched: a folder of games in them is 2.</summary>
    constexpr int ApplicationsDepth = 2;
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
    /// <summary>The updater's own folders in a game folder, which Linux's search never goes into.</summary>
    constexpr std::array<std::string_view, 2> UpdaterFolders = {MCContentList::UpdateFolder,
                                                                MCContentList::BackupFolder};
    constexpr const char* DialogTitle = "MechCommander Redux";
    /// <summary>The game's name in its painted window (MCAskOptions::Painted).</summary>
    constexpr std::string_view PaintedProduct = "MechCommander Redux HD";
    /// <summary>That window's headings: with no copy found, and with several.</summary>
    constexpr std::string_view NoneFoundHeading = "THE GAME'S FILES ARE NEEDED";
    constexpr std::string_view WhichCopyHeading = "WHICH COPY OF MECHCOMMANDER GOLD?";
    constexpr const char* QuitText = "Quit";
    constexpr const char* OtherFolderText = "Other Folder\xE2\x80\xA6";
    constexpr const char* ChooseFolderText = "Choose Folder\xE2\x80\xA6";
    /// <summary>What ends those two, and what stands for it in the game's own window, whose letters lack it.</summary>
    constexpr std::string_view Ellipsis = "\xE2\x80\xA6";
    constexpr std::string_view PlainEllipsis = "...";
    /// <summary>
    /// Port-only (Redux HD): the button that downloads the game into a setup's install (OffersDownload). One word, so it
    /// fits SDL's own Windows box too, every button one fixed width (where Windows' TaskDialog isn't there).
    /// </summary>
    constexpr const char* DownloadText = "Download";
    /// <summary>What the question says once the folder dialog it needs can't be shown (MCAskOptions::OwnWindow).</summary>
    constexpr std::string_view NoFolderDialogText =
        "This desktop can't show a folder dialog. Put the game's folder in the Games folder of your home folder, or "
        "start MechCommander Redux HD from a terminal with --data and the folder.";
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

    /// <summary>Whether <paramref name="name"/> is one of <paramref name="names"/>, in any case.</summary>
    bool IsOneOf(std::string_view name, std::span<const std::string_view> names)
    {
        return std::ranges::any_of(names, [&](std::string_view other) { return EqualsIgnoringCase(name, other); });
    }

    /// <summary>Whether a folder named <paramref name="name"/> is never searched (hidden, or in SkippedFolders).</summary>
    bool IsSkipped(std::string_view name)
    {
        return name.starts_with('.') || IsOneOf(name, SkippedFolders);
    }

    /// <summary>Whether <paramref name="folder"/> is one of UpdaterFolders, or in one.</summary>
    bool InUpdaterFolder(const std::filesystem::path& folder)
    {
        return std::any_of(folder.begin(), folder.end(),
                           [](const std::filesystem::path& part) { return IsOneOf(ToUtf8(part), UpdaterFolders); });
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

    /// <summary>A search of folders for installs, each folder read counted (see MaxFoldersSearched).</summary>
    class MCInstallSearch
    {
    public:
        /// <summary>Its finds go to <paramref name="found"/>; <paramref name="intoUpdaters"/>: UpdaterFolders too.</summary>
        MCInstallSearch(std::vector<std::filesystem::path>& found, MCGameFolder::MCSearchAllowance& allowance,
                        bool intoUpdaters)
            : _Found(found), _Allowance(allowance), _IntoUpdaters(intoUpdaters)
        {
        }

        /// <summary>Adds the installs in <paramref name="folder"/> and under it, <paramref name="depth"/> down.</summary>
        void Search(const std::filesystem::path& folder, int depth)
        {
            if (!_Allowance.Take())
            {
                return;
            }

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
                const std::string name = ToUtf8(subfolder.filename());

                if (IsSkipped(name) || (!_IntoUpdaters && IsOneOf(name, UpdaterFolders)))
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
                // Not even looked for with none left to read: the disk may be a slow network folder.
                if (!_Allowance.HasMore())
                {
                    return;
                }

                // In the platform's separators, so a path found inside reads as one built part by part.
                const std::filesystem::path path = app / std::filesystem::path(drive).make_preferred();
                std::error_code error;

                if (std::filesystem::is_directory(path, error) && !std::filesystem::is_symlink(path, error))
                {
                    Search(path, MCGameFolder::WineDriveDepth);
                }
            }
        }

    private:
        std::vector<std::filesystem::path>& _Found;
        MCGameFolder::MCSearchAllowance& _Allowance;
        bool _IntoUpdaters;
    };

    /// <summary>MCGameFolder::FindInstalls, going into UpdaterFolders too or not (<paramref name="intoUpdaters"/>).</summary>
    std::vector<std::filesystem::path> InstallsIn(const std::filesystem::path& root, int depth,
                                                  MCGameFolder::MCSearchAllowance& allowance, bool intoUpdaters)
    {
        std::vector<std::filesystem::path> found;

        if (!intoUpdaters && InUpdaterFolder(root))
        {
            return found;
        }

        MCInstallSearch search(found, allowance, intoUpdaters);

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

    /// <summary>The copies the question lists, numbered, each on a line of its own.</summary>
    std::string Numbered(std::span<const std::filesystem::path> listed)
    {
        std::string text;

        for (size_t i = 0; i < listed.size(); i++)
        {
            text += std::format("\n{}. {}", i + 1, ToUtf8(listed[i]));
        }

        return text;
    }

    /// <summary>How to choose again another time, in a paragraph of its own (Windows: nothing).</summary>
    std::string ChooseAgain([[maybe_unused]] std::string_view product)
    {
#if defined(__APPLE__)
        return std::format("\n\nTo choose again later, hold Option (\xE2\x8C\xA5) while {} opens.", product);
#elif defined(__linux__)
        return std::format("\n\nTo choose again later, start {} with {}=1 set.", product, ChooseVariable);
#else
        return {};
#endif
    }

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

        return std::format("Which copy of MechCommander Gold should MechCommander Redux play?\n{}{}", Numbered(listed),
                           ChooseAgain(DialogTitle));
    }

    /// <summary>What the painted window says under its heading, as <see cref="QuestionText"/>.</summary>
    std::string PaintedText(std::span<const std::filesystem::path> listed, bool offersDownload)
    {
        if (listed.empty())
        {
            return offersDownload ? "Download them, or choose the folder MechCommander Gold is in."
                                  : "Choose the folder MechCommander Gold is in.";
        }

        return Numbered(listed).substr(1) + ChooseAgain(PaintedProduct);
    }

    /// <summary><paramref name="question"/>, after <paramref name="notice"/> when there's one.</summary>
    std::string WithNotice(std::string_view notice, std::string question)
    {
        return notice.empty() ? question : std::format("{}\n\n{}", notice, question);
    }

    /// <summary>A button's word as the game's own window letters it: upper case, and nothing its letters lack.</summary>
    std::string OwnWindowLabel(std::string label)
    {
        if (const size_t dots = label.find(Ellipsis); dots != std::string::npos)
        {
            label.replace(dots, Ellipsis.size(), PlainEllipsis);
        }

        for (char& letter : label)
        {
            letter = static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
        }

        return label;
    }

    /// <summary>
    /// Asks which of <paramref name="listed"/> to play: its index, OtherFolderButton or QuitButton, or DownloadButton
    /// where the download is offered (<paramref name="offersDownload"/>), the default when no copy is listed. <paramref
    /// name="notice"/> is said first, when there's one.
    /// </summary>
    std::expected<int, std::string> AskWhich(std::span<const std::filesystem::path> listed, bool offersDownload,
                                             std::string_view notice, const MCGameFolder::MCAskOptions& options)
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

        // The game's own windows' words for the buttons, and the button an answer of theirs is.
        std::vector<std::string> words;

        for (const SDL_MessageBoxButtonData& button : buttons)
        {
            // (A copy's name stays as its folder's.)
            words.push_back(button.buttonID >= 0 ? button.text : OwnWindowLabel(button.text));
        }

        const std::vector<std::string_view> shown(words.begin(), words.end());
        const auto pressedBy = [&buttons](std::optional<size_t> answer)
        { return answer && *answer < buttons.size() ? buttons[*answer].buttonID : QuitButton; };

        if (options.Painted)
        {
            const auto answer = options.Painted(listed.empty() ? NoneFoundHeading : WhichCopyHeading,
                                                WithNotice(notice, PaintedText(listed, offersDownload)), shown);

            if (answer)
            {
                return pressedBy(*answer);
            }

            SDL_Log("The game's own window can't ask where MechCommander Gold is (%s): a message box does",
                    answer.error().c_str());
        }

        const std::string text = WithNotice(notice, QuestionText(listed, offersDownload));
        SDL_MessageBoxData box{};
        box.flags = SDL_MESSAGEBOX_INFORMATION;
        box.title = DialogTitle;
        box.message = text.c_str();
        box.numbuttons = static_cast<int>(buttons.size());
        box.buttons = buttons.data();
        int pressed = QuitButton;

        if (!options.NoSystemWindows && SDL_ShowMessageBox(&box, &pressed))
        {
            return pressed;
        }

        if (!options.OwnWindow)
        {
            return std::unexpected(std::format("Couldn't ask where MechCommander Gold is: {}", SDL_GetError()));
        }

        SDL_Log("No message box can ask where MechCommander Gold is (%s): the game's own window does", SDL_GetError());
        const auto answer = options.OwnWindow(text, shown);

        if (!answer)
        {
            return std::unexpected(std::format("Couldn't ask where MechCommander Gold is: {}", answer.error()));
        }

        return pressedBy(*answer);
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
#ifndef __linux__
        // (zenity 4, a Linux desktop's where it has no portal, shows no folder dialog given a word for its button.)
        SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_ACCEPT_STRING, "Choose");
#endif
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

    /// <summary>
    /// Says that <paramref name="folder"/> holds no copy of the game, in a message box unless there are none (<paramref
    /// name="noBoxes"/>: the painted window's question says it, and the tests').
    /// </summary>
    /// <returns>Empty once said, or what the question says as it's asked again where no message box can be shown.</returns>
    std::string ReportNoneIn(const std::filesystem::path& folder, bool noBoxes)
    {
        const std::string none = std::format("There's no MechCommander Gold in {}.", ToUtf8(folder));
        const std::string text =
            std::format("{}\n\nChoose the folder it's installed in: the one with SYSTEM.CFG and MCX.EXE.", none);

        if (noBoxes)
        {
            SDL_Log("%s", none.c_str());
            return none;
        }

        if (SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, DialogTitle, text.c_str(), nullptr))
        {
            return {};
        }

        SDL_Log("%s (and no message box: %s)", text.c_str(), SDL_GetError());
        return none;
    }
}

bool MCGameFolder::HasGameData(const std::filesystem::path& folder)
{
    // An update stopped midway may have set SYSTEM.CFG aside: the folder is still the game's, so the start finishes the
    // swap, or shows the recovery screen.
    if (HasGameConfig(folder))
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

bool MCGameFolder::HasGameConfig(const std::filesystem::path& folder)
{
    return HasFile(folder, GameDataFile);
}

bool MCGameFolder::IsInstall(const std::filesystem::path& folder)
{
    return HasFile(folder, GameProgramFile) && HasGameData(folder);
}

std::filesystem::path MCGameFolder::ProgramFolder()
{
    // SDL keeps the base path (null when it can't tell).
    const char* basePath = SDL_GetBasePath();
    const std::filesystem::path folder = basePath != nullptr ? FromUtf8(basePath) : std::filesystem::path();

#if defined(__linux__)
    if (const auto appImage = MCAppImage::Of(folder))
    {
        return appImage->Path.parent_path();
    }
#endif

    return folder;
}

void MCGameFolder::AddNew(std::vector<std::filesystem::path>& found, const std::vector<std::filesystem::path>& more)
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

std::vector<std::filesystem::path> MCGameFolder::FindInstalls(const std::filesystem::path& root, int depth)
{
    MCSearchAllowance allowance;
    return InstallsIn(root, depth, allowance, true);
}

std::vector<std::filesystem::path> MCGameFolder::FindInstalls(const std::filesystem::path& root, int depth,
                                                              MCSearchAllowance& allowance)
{
    return InstallsIn(root, depth, allowance, false);
}

std::filesystem::path MCGameFolder::AppBundle()
{
#if defined(__APPLE__)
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
            const std::filesystem::path holder = MCEditorApp::HolderOf(folder);
            return holder.empty() ? folder : holder;
        }
    }
#endif
    return {};
}

std::filesystem::path MCGameFolder::InstallFolder()
{
#if defined(__APPLE__)
    const std::filesystem::path bundle = AppBundle();
    return bundle.empty() ? std::filesystem::path() : bundle.parent_path() / InstalledGameFolder;
#elif defined(__linux__)
    const auto player = PlayerFolder();

    if (!player)
    {
        SDL_Log("The game's download has no folder: %s", player.error().c_str());
        return {};
    }

    return *player / InstalledGameFolder;
#else
    return ProgramFolder();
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

bool MCGameFolder::HoldsDownload(MCUpdateDisk& disk, const std::filesystem::path& folder)
{
    const auto record = MCInstalled::Read(disk, folder);
    return !record || record->Release != 0 || MCContentUpdater::InstallBegun(disk, folder);
}

std::expected<void, std::string> MCGameFolder::DownloadReady(MCUpdateDisk& disk, const std::filesystem::path& install)
{
    const auto notReady = [](std::string_view why)
    { return std::unexpected(std::format("The game can't be downloaded: {}.", why)); };

    if (HoldsDownload(disk, install))
    {
        if (const auto record = MCInstalled::Read(disk, install); !record)
        {
            return notReady(record.error());
        }
    }
    else
    {
        std::error_code error;
        const std::filesystem::file_type type = std::filesystem::symlink_status(install, error).type();

        if (type == std::filesystem::file_type::symlink)
        {
            return notReady(std::format("{} is a link to another folder", ToUtf8(install)));
        }

        if (type != std::filesystem::file_type::not_found)
        {
            const std::filesystem::path own = FromUtf8(MCContentList::UpdateFolder);
            std::filesystem::directory_iterator entry(install, error);

            // (The updater's own folder, from a download that never began, holds nothing of anyone's but an HD choice.)
            while (!error && entry != std::filesystem::directory_iterator() && entry->path().filename() == own)
            {
                entry.increment(error);
            }

            if (error)
            {
                return notReady(std::format("{} can't be read ({})", ToUtf8(install), error.message()));
            }

            if (entry != std::filesystem::directory_iterator())
            {
                return notReady(std::format("{} has other files in it", ToUtf8(install)));
            }
        }
    }

    if (const auto writable = MCContentUpdater::Writable(install); !writable)
    {
        return notReady(writable.error());
    }

    return {};
}

std::expected<bool, std::string> MCGameFolder::BeginDownload(MCUpdateDisk& disk, const std::filesystem::path& folder)
{
    if (HoldsDownload(disk, folder))
    {
        return true;
    }

    if (HasGameData(folder))
    {
        return MCContentSwap::UnderWay(disk, folder).value_or(true);
    }

    if (const auto ready = DownloadReady(disk, folder); !ready)
    {
        return std::unexpected(ready.error());
    }

    if (const auto begun = MCContentUpdater::BeginInstall(disk, folder); !begun)
    {
        return std::unexpected(begun.error());
    }

    return true;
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

bool MCGameFolder::HoldsRunning(const std::filesystem::path& gameFolder, const std::filesystem::path& install)
{
    std::error_code error;
    const bool same = std::filesystem::equivalent(gameFolder, install, error);

    if (error)
    {
        SDL_Log("Updates: whether the program is in the game folder can't be told (%s): taken as it is",
                error.message().c_str());
        return true;
    }

    return same;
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

std::filesystem::path MCGameFolder::MCFound::Only() const
{
    return !CutShort && Installs.size() == 1 ? Installs.front() : std::filesystem::path();
}

MCGameFolder::MCFound MCGameFolder::FindInUsualPlaces()
{
    MCFound places;
    std::vector<std::filesystem::path>& found = places.Installs;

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
        return places;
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
    MCSearchAllowance allowance;

    // The program's own folder and those in it.
    if (const std::filesystem::path folder = ProgramFolder(); !folder.empty())
    {
        AddNew(found, FindInstalls(folder, 1, allowance));
    }

    // The game downloaded before: one folder of the player's own, looked at even once the allowance has run out.
    if (const std::filesystem::path install = InstallFolder(); !install.empty() && IsInstall(install))
    {
        AddNew(found, {install});
    }

    if (const char* prefix = SDL_getenv("WINEPREFIX"); prefix != nullptr && *prefix != '\0')
    {
        AddNew(found, MCHomeSearch::FindInPrefix(FromUtf8(prefix), allowance));
    }

    if (const char* home = SDL_getenv("HOME"); home != nullptr && *home != '\0')
    {
        AddNew(found, MCHomeSearch::Find(FromUtf8(home), allowance));
    }

    places.CutShort = allowance.RanOut();

    if (places.CutShort)
    {
        SDL_Log("Game search: it ended at %d folders: a copy past them isn't found", MaxFoldersSearched);
    }
#endif

    return places;
}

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

std::expected<std::filesystem::path, std::string> MCGameFolder::PlayerFolder()
{
    const std::unique_ptr<char, decltype(&SDL_free)> prefPath(SDL_GetPrefPath(nullptr, "MechCommander Redux"),
                                                              &SDL_free);

    if (prefPath == nullptr)
    {
        return std::unexpected(std::format("No save folder: {}", SDL_GetError()));
    }

    return MCFileSystem::FromUtf8(prefPath.get());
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

std::string MCGameFolder::RememberFound(const std::filesystem::path& userFolder, const std::filesystem::path& folder)
{
    if (const std::filesystem::path now = Remembered(userFolder); !now.empty())
    {
        SDL_Log("Game folder: %s stays the one remembered, not %s", ToUtf8(now).c_str(), ToUtf8(folder).c_str());
        return {};
    }

    return Remember(userFolder, folder);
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
                                                                    MCOptionalRef<const std::filesystem::path> download,
                                                                    const MCAskOptions& options)
{
    std::vector<std::filesystem::path> listed(found.begin(), found.end());
    listed.resize(std::min(listed.size(), MaxListed));
    std::string notice = options.Notice;
    // Linux's question looks closer at what's picked (MCAskOptions); the Mac's and Windows' answers stay as they were.
    const bool looksCloser = options.OwnWindow || options.Painted;
    const bool noBoxes = options.NoSystemWindows || options.Painted;

    for (;;)
    {
        const auto pressed = AskWhich(listed, download.has_value(), notice, options);
        notice.clear();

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
            if (const auto ready = options.Ready ? options.Ready() : std::expected<void, std::string>(); !ready)
            {
                SDL_Log("%s", ready.error().c_str());
                notice = ready.error();
                continue;
            }

            return download->get();
        }

        if (*pressed >= 0 && static_cast<size_t>(*pressed) < listed.size())
        {
            const std::filesystem::path& copy = listed[static_cast<size_t>(*pressed)];

            // The question may have stood for long: a copy gone since is none to start, nor a place for a download.
            if (looksCloser && !HasGameData(copy))
            {
                notice = ReportNoneIn(copy, noBoxes);
                continue;
            }

            return copy;
        }

        std::expected<std::filesystem::path, std::string> picked = options.Picked;

        if (!options.NoSystemWindows)
        {
            picked = PickFolder();
        }
        else if (options.Picked.empty())
        {
            picked = std::unexpected("there's none");
        }

        if (!picked)
        {
            if (!looksCloser)
            {
                return std::unexpected(picked.error());
            }

            SDL_Log("The folder can't be chosen: %s", picked.error().c_str());
            notice = NoFolderDialogText;
            continue;
        }

        if (picked->empty())
        {
            continue;
        }

        if (!(looksCloser && InUpdaterFolder(*picked)) &&
            (HasGameData(*picked) || (options.Unfinished && options.Unfinished(*picked))))
        {
            return *picked;
        }

        MCSearchAllowance allowance;
        std::vector<std::filesystem::path> inside = InstallsIn(*picked, ChosenFolderDepth, allowance, !looksCloser);

        // The one copy found in a search cut short may not be the only one: it's asked about.
        if (inside.size() == 1 && !(looksCloser && allowance.RanOut()))
        {
            return inside.front();
        }

        if (inside.empty())
        {
            notice = ReportNoneIn(*picked, noBoxes);
            continue;
        }

        inside.resize(std::min(inside.size(), MaxListed));
        listed = std::move(inside);
    }
}
