#include "stdafx.h"
#include "window/WindowProgram.h"
#include "EditorFiles.h"
#include "EditorHdArt.h"
#include "EditorPath.h"
#include "EditorText.h"
#include "GameUpdate.h"
#include "MissionRecordSet.h"
#include "resource.h"
#include "update/MCUpdateLock.h"
#include "window/MainWindow.h"
#include "window/WindowNumbers.h"
#include "window/WindowScript.h"

#include <cerrno>
#include <format>
#include <ostream>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace
{
    constexpr int WENT_WELL = 0;
    constexpr int WENT_WRONG = 1;
    constexpr char SCRIPT_DRIVER[] = "dummy";

    /// <summary>The pixels a point can be.</summary>
    constexpr float SMALLEST_SCALE = 0.5f;
    constexpr float LARGEST_SCALE = 4.0f;

    /// <summary>A side of the window, in points; none for one that is no number or can't be.</summary>
    std::optional<int32_t> sideOf(std::string_view text)
    {
        const std::optional<int32_t> side = wholeNumberOf(text);
        return side.has_value() && EditorSettings::isSide(*side) ? side : std::nullopt;
    }

    /// <summary>Starts SDL's video, and ends it.</summary>
    class Video
    {
    public:
        explicit Video(bool isScript)
        {
            if (isScript)
            {
                // Nothing on the screen, but for what the environment asks for: the Mac's own menu bar is checked so.
                SDL_SetHint(SDL_HINT_VIDEO_DRIVER, SCRIPT_DRIVER);
                SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
            }

            isStarted = SDL_Init(SDL_INIT_VIDEO);
        }

        ~Video() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
        Video(const Video&) = delete;
        Video& operator=(const Video&) = delete;

        bool isStarted = false;
    };

    /// <summary>
    /// The turn to be the one editor on a game's folder: the system's lock on the folder itself, so nothing is written
    /// there, and one that quits or crashes lets go.
    /// </summary>
    class EditorTurn
    {
    public:
        explicit EditorTurn(const std::filesystem::path& folder)
            : _folder(open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC))
        {
            int taken = 0;

            do
            {
                taken = flock(_folder, LOCK_EX | LOCK_NB);
            } while (taken != 0 && errno == EINTR);

            // A folder that can't be locked, as some of a network's, is no reason not to open.
            _isAnothers = taken != 0 && errno == EWOULDBLOCK;
        }

        ~EditorTurn()
        {
            if (_folder >= 0)
            {
                close(_folder);
            }
        }

        EditorTurn(const EditorTurn&) = delete;
        EditorTurn& operator=(const EditorTurn&) = delete;

        /// <summary>Whether another editor has it.</summary>
        bool isAnothers() const { return _isAnothers; }

    private:
        int _folder;
        bool _isAnothers = false;
    };

    /// <summary>The game's program, and where an app keeps its own, from the app's folder.</summary>
    constexpr std::string_view GAME_PROGRAM = "MechCommander Redux";
    constexpr std::string_view APP_EXTENSION = ".app";
    constexpr std::string_view APP_PROGRAMS = "Contents/MacOS";

    constexpr char ALREADY_OPEN[] = "The map editor is already open.";
    constexpr char NO_GAME[] = "The map editor didn't find MechCommander Gold.\n\nStart the game first, then open the "
                               "editor again.";

    /// <summary>Tells the map maker why the editor doesn't open.</summary>
    int notOpened(const std::string& why, bool isScript, std::ostream& out)
    {
        out << why << '\n';

        if (!isScript &&
            !SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, static_cast<LPCTSTR>(resourceText(IDS_MCEDITOR)),
                                      why.c_str(), nullptr))
        {
            out << "The message can't be shown: " << SDL_GetError() << '\n';
        }

        return WENT_WRONG;
    }

    /// <summary>What keeps the editor from opening on the game in <paramref name="folder"/>; none when nothing does.</summary>
    std::optional<std::string> whyNot(const CString& folder)
    {
        if (!IsGameFolder(folder))
        {
            return std::format(
                "{} isn't a MechCommander Gold folder: it has no SYSTEM.CFG.\n\nStart the editor with -d and "
                "the game's folder.",
                static_cast<LPCTSTR>(folder));
        }

        if (const std::vector<CString> missing = MissingEditorFiles(folder); !missing.empty())
        {
            return std::format("The game's Teditor folder is missing {} of the editor's files, the first of them {}.",
                               missing.size(), static_cast<LPCTSTR>(missing.front()));
        }

        return std::nullopt;
    }
}

std::expected<WindowOptions, std::string> windowOptionsOf(std::span<const std::string> arguments)
{
    WindowOptions options;

    for (size_t i = 0; i < arguments.size(); i += 2)
    {
        const std::string& name = arguments[i];
        const std::string value = i + 1 < arguments.size() ? arguments[i + 1] : std::string();
        bool isKnown = true;

        if (name == "--window-script")
        {
            options.script = std::u8string(value.begin(), value.end());
            isKnown = !value.empty();
        }
        else if (name == "--window-size")
        {
            const size_t cross = (std::min)(value.find('x'), value.size());
            const auto width = sideOf(std::string_view(value).substr(0, cross));
            const auto height = sideOf(std::string_view(value).substr((std::min)(cross + 1, value.size())));
            isKnown = width.has_value() && height.has_value();
            options.size = isKnown ? std::optional(std::pair(*width, *height)) : std::nullopt;
        }
        else if (name == "--window-scale")
        {
            options.scale = numberOf(value);
            isKnown = options.scale.has_value() && *options.scale >= SMALLEST_SCALE && *options.scale <= LARGEST_SCALE;
        }
        else if (name == "--window-theme")
        {
            options.isDark = value == "dark";
            isKnown = value == "dark" || value == "light";
        }
        else if (name == "--window-settings")
        {
            options.settings = std::u8string(value.begin(), value.end());
            isKnown = !value.empty();
        }
        else
        {
            isKnown = false;
        }

        if (!isKnown)
        {
            return std::unexpected(std::format("The editor doesn't know {} {}", name, value));
        }
    }

    return options;
}

std::filesystem::path gameProgramFor(const std::filesystem::path& editor)
{
    const std::filesystem::path beside = editor.parent_path() / GAME_PROGRAM;
    std::error_code error;

    if (std::filesystem::exists(beside, error))
    {
        return beside;
    }

    // Up from <folder>/<app>/Contents/MacOS/<program>; a program in no app has the game's app beside it.
    const std::filesystem::path app = editor.parent_path().parent_path().parent_path();
    const std::filesystem::path folder = app.extension() == APP_EXTENSION ? app.parent_path() : editor.parent_path();
    std::filesystem::path first;

    for (std::filesystem::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        const std::filesystem::path program = it->path() / APP_PROGRAMS / GAME_PROGRAM;
        std::error_code unread;

        if (it->path().extension() == APP_EXTENSION && std::filesystem::exists(program, unread) &&
            (first.empty() || program < first))
        {
            first = program;
        }
    }

    return first.empty() ? beside : first;
}

std::filesystem::path windowSettingsIn(const std::filesystem::path& player)
{
    return player / EditorSettings::FILE_NAME;
}

int runEditorWindow(const WindowOptions& options, std::ostream& out)
{
    const bool isScript = !options.script.empty();
    const Video video(isScript);

    if (!video.isStarted)
    {
        out << "The editor's window can't be opened: " << SDL_GetError() << '\n';
        return WENT_WRONG;
    }

    if (!options.isGameKnown)
    {
        return notOpened(NO_GAME, isScript, out);
    }

    const CString folder = EditorDataPath();

    if (const std::optional<std::string> why = whyNot(folder); why.has_value())
    {
        return notOpened(*why, isScript, out);
    }

    const EditorTurn turn(filePath(folder));

    if (turn.isAnothers())
    {
        return notOpened(ALREADY_OPEN, isScript, out);
    }

    const auto lock = holdGameUpdates(filePath(folder));

    if (!lock)
    {
        return notOpened(lock.error(), isScript, out);
    }

    EditorHdArt::setPlayerFolder(options.player);
    EditorHdArt::get().open(folder);
    MainWindow::Options asked{
        .scale = options.scale, .isDark = options.isDark, .settings = options.settings, .isHidden = isScript};
    asked.startGame = options.startGame;

    if (options.size.has_value())
    {
        asked.size = EditorSettings::Size{options.size->first, options.size->second};
    }

#ifdef __APPLE__
    // The unseen video has no menu bar.
    if (std::string_view(SDL_GetCurrentVideoDriver()) != SCRIPT_DRIVER)
    {
        asked.makeMenuBar = [](MenuBar::State state, MenuBar::Chosen chosen)
        { return makeMacMenuBar(std::move(state), std::move(chosen), ID_APP_ABOUT, ID_APP_EXIT); };
    }
#endif

    std::unique_ptr<WindowScript> script;
    MainWindow* window = nullptr;

    if (isScript)
    {
        auto read = WindowScript::read(options.script, out);

        if (!read)
        {
            return notOpened(read.error(), isScript, out);
        }

        script = std::move(*read);
        asked.showMessage = [&script](const EditorMessage& message) { return script->answer(message); };
        asked.askFile = [&script](const SaveAsked& file) { return script->chooseFile(file); };
        asked.whenIdle = [&script, &window, first = options.whenOpen]() mutable
        {
            // It may show a box, which the script's steps are then in.
            if (const auto open = std::exchange(first, {}); open)
            {
                open(*window);
                return;
            }

            script->step(*window);
        };
    }

    auto made = MainWindow::make(std::move(asked));

    if (!made)
    {
        return notOpened(made.error(), isScript, out);
    }

    window = made->get();

    // The maps' missions are listed from the database, which stays open; it has said why it can't be.
    if (window->mapDocument().openMissions() == nullptr)
    {
        return WENT_WRONG;
    }

    if (const auto ran = window->run(); !ran)
    {
        return notOpened(ran.error(), isScript, out);
    }

    if (isScript && script->failure().has_value())
    {
        out << options.script.filename().string() << ", " << *script->failure() << '\n';
        return WENT_WRONG;
    }

    return WENT_WELL;
}
