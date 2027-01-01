#include "stdafx.h"
#ifdef __linux__
#include "MCAppImage.h"
#include "MCAppImageBackend.h"
#include "MCSteamVariables.h"
#endif
#include "MCConsole.h"
#include "MCContentAtStart.h"
#include "MCCrashTrace.h"
#include "MCDisplayDriver.h"
#include "MCEditorApp.h"
#include "MCGameFolder.h"
#include "MCHttpGet.h"
#include "MCIceTrial.h"
#include "MCMcoClient.h"
#include "MCMcoProbe.h"
#include "MCMemorySystem.h"
#include "../MCEditor/MapCommand.h"
#include "MCRestart.h"
#include "MCSystemTrust.h"
#include "MCTelemetryBackend.h"
#include "MCSystemKeys.h"
#include "MCTouchpadWatch.h"
#include "MCVersion.h"
#include "MCWebSocketOpen.h"
#include "abl/MCAblRuntime.h"
#include "gui/MCGuiGlobals.h"
#include "gui/MCGuiStartup.h"
#include "iface/MCTouchpadTaps.h"
#include "logistics/MCAddedMaps.h"
#include "logistics/MCCoopCampaign.h"
#include "logistics/MCDriverNotice.h"
#include "logistics/MCMainMenuScreen.h"
#include "logistics/MCMods.h"
#include "main/MCBenchmark.h"
#include "main/MCFanCampaign.h"
#include "main/MCHdSettings.h"
#include "main/MCMapTrial.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "main/MCUpdater.h"
#include "linkup/MCSessionManager.h"
#include "lib/MCFatal.h"
#include "lib/MCThreadKeeper.h"
#include "network/MCInternetGame.h"
#include "network/MCMcoContent.h"
#include "network/MCMcoRooms.h"
#include "network/MCMcoSwitch.h"
#include "network/MCMultiPlayer.h"
#include "network/MCIntroNote.h"
#include "network/MCLobbyUpdate.h"
#include "network/MCRejoinNote.h"
#include "platform/MCAllocator.h"
#include "platform/MCFileSystem.h"
#include "platform/MCInput.h"
#include "save/MCMissionSave.h"
#include "sprite/MCHdArt.h"
#include "sprite/MCWeatherPace.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlSystem.h"
#include "update/MCContentList.h"
#include "update/MCContentRemoval.h"
#include "update/MCContentSwap.h"
#include "update/MCContentUpdater.h"
#include "update/MCHttpSource.h"
#include "update/MCInstalled.h"
#include "update/MCReleaseCopy.h"
#include "update/MCReleaseFile.h"
#include "update/MCReleaseHosts.h"
#include "update/MCSignedFile.h"
#include "update/MCUpdateDisk.h"
#include "update/MCUpdateLock.h"

#if defined(__APPLE__)
#include "MCSparkleUpdater.h"
#elif defined(_WIN32)
#include "MCSetupRun.h"
#include "update/MCSetupBackend.h"
#endif

#ifndef _WIN32
#include <unistd.h>
#endif

namespace
{
    /// <summary>What the command line asks for: the two folders and the words passed on to the game.</summary>
    struct MCLaunchOptions
    {
        std::filesystem::path DataFolder;
        std::filesystem::path UserFolder;
        /// <summary>
        /// Where the player's settings are kept when it isn't <see cref="UserFolder"/>: a launcher's match keeps the
        /// player's own (MCFileSystem::SetSettingsRoot); empty, the user folder keeps them.
        /// </summary>
        std::filesystem::path SettingsFolder;
        std::string GameCommandLine;
        /// <summary>--remove-content: the content goes, and the game doesn't start (the Windows uninstaller's).</summary>
        bool RemoveContent = false;
        /// <summary>--even-if-running: with --remove-content, the content goes while other copies still run.</summary>
        bool EvenIfRunning = false;
        /// <summary>--get-content: the content a first start gets comes, and the game doesn't start (the Windows setup's).</summary>
        bool GetContent = false;
        /// <summary>--open-update: the game opens on UPDATE, past the intro movies (a launcher's "update Redux HD").</summary>
        bool OpenUpdate = false;
        /// <summary>--report: where --remove-content says why it failed (the uninstaller shows it); empty, nowhere.</summary>
        std::filesystem::path ReportFile;
        /// <summary>--campaign: the fan campaign the start plays (main/MCFanCampaign.h); without it, the game's own data.</summary>
        std::optional<std::string> Campaign;
    };

    /// <summary>The command line's words for the content's removal, and for getting it.</summary>
    constexpr std::string_view RemoveContentOption = "--remove-content";
    constexpr std::string_view EvenIfRunningOption = "--even-if-running";
    constexpr std::string_view ReportOption = "--report";

    /// <summary>
    /// --remove-content's exit codes, which the uninstaller reads: removed; not all removed; nothing removed, as
    /// another copy of the game is running (under Wine the uninstaller then offers --even-if-running).
    /// </summary>
    constexpr int ContentRemovedCode = 0;
    constexpr int ContentNotRemovedCode = 1;
    constexpr int CopyRunningCode = 2;
    constexpr std::string_view GetContentOption = "--get-content";
    constexpr std::string_view OpenUpdateOption = "--open-update";

    /// <summary>What the game's messages are titled: its name.</summary>
    constexpr std::string_view MessageTitle = MCReportTitle;
    /// <summary>
    /// How long a quitting game waits for its internet game's leaving to reach the service, each socket's close through
    /// (MCWebSocket::Finished; the trial's wait; the service frees a place it isn't told of after 5 minutes).
    /// </summary>
    constexpr auto InternetLeaveWait = std::chrono::milliseconds(500);

    /// <summary>
    /// The lowest content release this program plays (SPEC-install-and-updates.md's The content list; 0: any): a copy
    /// with an older one gets the release at its start, before anything opens, as a first start does.
    /// </summary>
    constexpr uint64_t LowestContentRelease = 0;

    /// <summary>
    /// This platform's name in release.json. One the releases have no program for has its own too: the Mac's program is
    /// never taken for it (update/MCContentUpdater.h's MCOffer::ByHand).
    /// </summary>
#if defined(_WIN32)
    constexpr std::string_view ReleasePlatform = MCReleaseFile::WindowsPlatform;
#elif defined(__APPLE__)
    constexpr std::string_view ReleasePlatform = MCReleaseFile::MacPlatform;
#else
    constexpr std::string_view ReleasePlatform = MCReleaseFile::LinuxPlatform;
#endif

    /// <summary>The command line's help text.</summary>
    constexpr std::string_view UsageText =
        "MechCommander Redux HD " MC_VERSION_SHOWN ", commit " MC_VERSION_COMMIT "\n\n"
        "MCRedux [-d|--data <install folder>] [--user <save folder>] [--campaign <id>] [game options]\n\n"
        "  -d, --data     - The MechCommander Gold install; without it, or when it has no\n"
        "                   SYSTEM.CFG, the current folder, then the executable's folder;\n"
        "                   without any, the folder chosen last time or found, else ask.\n"
        "  --open-update  - Open on UPDATE, which looks for a newer version, past the intro\n"
        "  --get-content  - Download the game's files into the install (or the --data\n"
        "                   folder) as its first start does, in the same window, and quit\n"
        "                   without starting the game: exit code 0 once they're in place\n"
        "                   or when none are needed, 1 when the player quit or it failed\n"
        "  --remove-content - Remove the game's downloaded files from the install (or the\n"
        "                   --data folder), leaving the player's own, and quit\n"
        "  --report <file> - With --remove-content: why it failed, written to the file\n"
        "  --even-if-running - With --remove-content: remove them while other copies of\n"
        "                   the game still run (exit code 2 without it, when one does)\n"
        "  --ice-trial host | join <code> [--relay-only] [--seconds n] [--out <file>]\n"
        "                 - The internet games' trial: a link through the trial service\n"
        "  --mco-probe guest | sign-in | create [--name n] [--seconds n] [--user <folder>]\n"
        "                 - Signs in to MechCommander Online and lists its rooms\n"
#ifndef _WIN32
        "  --map check | build | show | picture | play | new | edit | pack <map> [--json]\n"
        "                 - Checks, builds, shows, pictures, plays, makes or changes a map of\n"
        "                   the --data folder's, with no window, or packs it as one file to\n"
        "                   send; --map alone says how\n"
        "  --map add <file> | remove <map> | list [--json]\n"
        "                 - Puts a map someone sent (.mcgmap) in the game's Maps folder, takes\n"
        "                   one out or lists them\n"
        "  --mod check | pack | add | remove | list [--json]\n"
        "                 - Says what a mod changes in the game, packs it as one zip to send, puts\n"
        "                   it in the game's Mods folder, takes it out or lists those there;\n"
        "                   --mod alone says how\n"
#endif
        "  --user         - Where saves, prefs and temp files go (default: the SDL pref path)\n"
        "  --campaign <id> - Start in the fan campaign the install's Campaigns\\<id> holds,\n"
        "                   its saves its own (without it, the game's own data)\n"
        "                   game options, as MCX.EXE takes them.\n"
        "  -mission <n>   - Start game segment n of SYSTEM.CFG's missionName (skips logistics)\n"
        "  -benchmark [words] - Play the trailer's canyon battle and a pan round the map at\n"
        "                   real time, then quit: its frames in benchmark-<variant>.txt and\n"
        "                   its summary added to benchmarks.txt, in the save folder. Words,\n"
        "                   by commas: a weather (clear, rain, downpour, lightsnow, snow,\n"
        "                   blizzard), a time of day (day, dusk, night), hd or original\n"
        "                   (default clear,day,hd); the window and vsync as the game's own\n"
        "  --preview-map <name> - Open multiplayer map <name> (data\\savegame\\<name>.mpk,\n"
        "                   the game folder's copy over the save folder's) as the map\n"
        "                   editor's Preview does: nobody playing, paused once it starts,\n"
        "                   the whole map and every unit shown, the camera free. RESUME\n"
        "                   lets the computer's units play; ABORT MISSION (or Enter while\n"
        "                   paused) quits, with no results\n"
        "  -load <file>   - Load a saved game\n"
        "  -host [port]   - Host a multiplayer game (default port 28800)\n"
        "  -join <addr>   - Join a multiplayer game at host[:port]\n"
        "  -internet      - With -host: host an internet game (its code in the room's\n"
        "                   chat); with -join <code>: join the internet game with that code\n"
        "  -public        - With -host -internet: list the game, its links through relays only\n"
        "  -player <name> - Player callsign / name\n"
        "  -session <name>- Session / room name\n"
        "  -maxplayers <n>- Maximum players for host (2..6)\n"
        "  -port <port>   - Network port (default 28800)\n";

    /// <summary>
    /// Shows <paramref name="text"/> to the player: on the terminal MCRedux was started from, else in a message box.
    /// </summary>
    void Report(const std::string& text, bool isError)
    {
        if (MCConsole::HasOutput())
        {
            (isError ? std::cerr : std::cout) << text << "\n";
            return;
        }

        SDL_ShowSimpleMessageBox(isError ? SDL_MESSAGEBOX_ERROR : SDL_MESSAGEBOX_INFORMATION,
                                 std::string(MessageTitle).c_str(), text.c_str(), nullptr);
    }

    /// <summary>
    /// Port-only (Redux HD): whether the start's windows wear the shared installer's look, one window from the question to
    /// the download's end (MCFirstStartPainting.h): Linux's, which has no installer.
    /// </summary>
    constexpr bool PaintsStart =
#ifdef __linux__
        true;
#else
        false;
#endif

#ifdef __linux__
    /// <summary>
    /// The start's messages and its question in the game's own window (MCFirstStart::Ask), where the desktop shows no
    /// message box (Wayland without zenity): their headings, and the most lines the question takes, for the long paths of
    /// the copies it lists.
    /// </summary>
    constexpr std::string_view StoppedHeading = "THE GAME DIDN'T START.";
    constexpr std::string_view WhichGameHeading = "MECHCOMMANDER GOLD";
    constexpr size_t MostQuestionLines = 24;
#endif

#ifndef _WIN32
    /// <summary>
    /// Shows <paramref name="text"/>, an error <see cref="Report"/> has written, in a message box unless MCRedux was
    /// started from a terminal: opened from the Finder or a Linux desktop it has none, so the text would reach no one. On
    /// Linux it's in the game's own window where no message box can be shown.
    /// </summary>
    void ShowWithoutTerminal(const std::string& text)
    {
        if (isatty(STDERR_FILENO) != 0 ||
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, std::string(MessageTitle).c_str(), text.c_str(), nullptr))
        {
            return;
        }

        SDL_Log("The start's message can't be shown in a message box: %s", SDL_GetError());
#ifdef __linux__
        constexpr std::array<std::string_view, 1> Buttons = {MCFirstStart::QuitButton};
        static_cast<void>(MCFirstStart::Ask(StoppedHeading, text, Buttons, {.MostLines = MostQuestionLines}));
#endif
    }
#endif

    /// <summary>
    /// Shows <paramref name="text"/>, why the game doesn't start, as <see cref="Report"/> does, and on the Mac and Linux in
    /// a message box where there's no terminal.
    /// </summary>
    void ReportStop(const std::string& text)
    {
        Report(text, true);
#ifndef _WIN32
        ShowWithoutTerminal(text);
#endif
    }

    /// <summary>
    /// Shows <paramref name="text"/>, an error before the game's folder is found, followed on a terminal by <paramref
    /// name="help"/> (the usage: a message box only needs the error). On Linux it's in a message box where there's no
    /// terminal; the Mac's goes to the terminal alone, so a script that names no game there has no box to wait on.
    /// </summary>
    void ReportEarlyStop(const std::string& text, std::string_view help = {})
    {
        Report(MCConsole::HasOutput() && !help.empty() ? std::format("{}\n\n{}", text, help) : text, true);
#ifdef __linux__
        ShowWithoutTerminal(text);
#endif
    }

    /// <summary>
    /// Port-only (SPEC-menus.md): whether the remade menus' files, which come with the program (the Mac app's resources,
    /// beside the programs on Windows and Linux), load; when they don't, the player is told how to repair the copy, and the game
    /// doesn't start. Should the menus fail once the game is going, it stops with the same words (MCRmlFlow::Broken).
    /// </summary>
    bool MenusLoad()
    {
        return MCRmlFlow::FilesLoad(MCRmlFiles::AppFolder(),
                                    [](std::string_view missing) { ReportStop(MCWithRepair(missing)); });
    }

    /// <summary>
    /// Whether <paramref name="folder"/> awaits its first install (an installer prepared it, and the game downloads its
    /// content): only in a build that updates its content (<paramref name="contentUpdates"/>).
    /// </summary>
    bool AwaitsInstall(const std::filesystem::path& folder, bool contentUpdates)
    {
        const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
        return contentUpdates && !folder.empty() &&
#ifdef __linux__
               // (An HD choice alone, in a copy of the player's own, awaits nothing.)
               MCContentUpdater::InstallBegun(*disk, folder) &&
#endif
               MCContentUpdater::AwaitsInstall(*disk, folder);
    }

#ifdef __linux__
    /// <summary>
    /// Linux's question of which copy to play (MCGameFolder::Ask), with the game's download offered into <paramref
    /// name="install"/>, where <paramref name="offersDownload"/>: in the start's painted <paramref name="window"/>; else
    /// in a message box, or in a plain window where the desktop shows none. An install there that has lost its game is
    /// told of: there's no setup to run again, and the download gets what's missing. A folder picked where a download
    /// isn't finished goes on with it, in a build that updates its content (<paramref name="contentUpdates"/>). Its windows
    /// copy <paramref name="log"/> for the player who asks.
    /// </summary>
    MCGameFolder::MCAskOptions LinuxQuestion(const std::filesystem::path& install, bool offersDownload,
                                             bool contentUpdates, const MCFirstStart::MCStartLog& log,
                                             MCFirstStart::MCKeptWindow& window)
    {
        using MCContentUpdater::MCSetupInstall;
        MCGameFolder::MCAskOptions options{
            .Painted =
                [&log, &window](std::string_view heading, std::string_view text,
                                std::span<const std::string_view> buttons)
            {
                return MCFirstStart::TryAsk(
                    heading, text, buttons,
                    {.Log = log, .MostLines = MostQuestionLines, .Painted = PaintsStart, .Kept = window});
            },
            .OwnWindow =
                [&log](std::string_view text, std::span<const std::string_view> buttons)
            {
                return MCFirstStart::TryAsk(WhichGameHeading, text, buttons,
                                            {.Log = log, .MostLines = MostQuestionLines});
            },
            .Ready = [install] { return MCGameFolder::DownloadReady(*MakeDisk(), install); },
            .Unfinished = [contentUpdates](const std::filesystem::path& folder)
            { return AwaitsInstall(folder, contentUpdates); }};

        if (offersDownload && MCContentUpdater::SetupInstallOf(*MakeDisk(), install) == MCSetupInstall::Kept &&
            !MCContentUpdater::AwaitsInstall(*MakeDisk(), install))
        {
            options.Notice =
                std::format("The game downloaded to {} has lost some of its files. Download gets them again.",
                            MCFileSystem::ToUtf8(install));
        }

        return options;
    }
#endif

    /// <summary>The game's folder found at the start (<see cref="FindGameData"/>).</summary>
    struct MCGameFound
    {
        /// <summary>The folder; empty when the player quits.</summary>
        std::filesystem::path Folder;
        /// <summary>
        /// Linux: the search found it, and it's to be remembered once the game has read its SYSTEM.CFG: a copy the game
        /// can't play isn't kept to. A choice made before, or in another start since, stays (MCGameFolder::RememberFound).
        /// </summary>
        bool RememberOnceRead = false;
    };

    /// <summary>
    /// The game's folder: the first of the --data folder (when given), the current folder and the program's folder (on
    /// Linux the AppImage's, MCGameFolder::ProgramFolder) that holds the game's data. Without --data, then the folder an
    /// installer prepared for its first start (in a build that updates its content, <paramref name="contentUpdates"/>),
    /// the folder chosen last time, the one copy in the usual places (MCGameFolder), or the player's choice, remembered
    /// for next time. On Linux, where the question chose the download, the folder chosen last time comes before one a
    /// download waits in, the current and the program's folder too, and MCREDUX_CHOOSE_FOLDER before both. The folder is
    /// empty when the player quits; an error naming every folder tried when --data names no game (a script gets no
    /// questions), or why the question can't be asked. Linux's question opens <paramref name="window"/>, and leaves it
    /// open; it copies <paramref name="log"/> for the player who asks.
    /// </summary>
    std::expected<MCGameFound, std::string> FindGameData(const std::filesystem::path& dataArgument,
                                                         const std::filesystem::path& userFolder, bool contentUpdates,
                                                         [[maybe_unused]] const MCFirstStart::MCStartLog& log,
                                                         [[maybe_unused]] MCFirstStart::MCKeptWindow& window)
    {
        std::vector<std::filesystem::path> candidates;

        if (!dataArgument.empty())
        {
            candidates.push_back(dataArgument);
        }

        std::error_code error;
        candidates.push_back(std::filesystem::current_path(error));

        if (std::filesystem::path folder = MCGameFolder::ProgramFolder(); !folder.empty())
        {
            candidates.push_back(std::move(folder));
        }

        const bool choose = MCGameFolder::ChoiceRequested();
        const std::filesystem::path remembered = MCGameFolder::Remembered(userFolder);
#ifdef __linux__
        // (An unfinished download picked where the question was asked is remembered too, and goes on.)
        const auto playsRemembered = [&]
        {
            return !choose && !remembered.empty() &&
                   (MCGameFolder::HasGameData(remembered) || AwaitsInstall(remembered, contentUpdates));
        };

        // The download was chosen where the question is asked: asked again, or another copy chosen since, it waits.
        const auto installFirst = [&] { return !choose && !playsRemembered(); };
#else
        const auto playsRemembered = [&]
        { return !choose && !remembered.empty() && MCGameFolder::HasGameData(remembered); };
        // The copy the player just installed is the one they mean to play, whatever was chosen before.
        constexpr auto installFirst = [] { return true; };
#endif
        std::string tried;

        for (const std::filesystem::path& folder : candidates)
        {
            // A first install takes its turn even once it's downloaded and only has to go in.
            if (!folder.empty() && (AwaitsInstall(folder, contentUpdates) ? !dataArgument.empty() || installFirst()
                                                                          : MCGameFolder::HasGameData(folder)))
            {
                return MCGameFound{.Folder = folder};
            }

            tried += std::format("\n  {}", MCFileSystem::ToUtf8(folder));
        }

        if (!dataArgument.empty())
        {
            return std::unexpected(std::format("No SYSTEM.CFG found in:{}\nRun MCRedux from the MechCommander Gold "
                                               "install, put it beside the install, or point -d/--data at it.",
                                               tried));
        }

        if (const std::filesystem::path installed = MCGameFolder::InstallFolder();
            installFirst() && AwaitsInstall(installed, contentUpdates))
        {
#ifdef __linux__
            // Gone on with by itself, it's no new choice: a copy chosen before stays remembered, its disk perhaps away.
            const std::string error = MCGameFolder::RememberFound(userFolder, installed);
#else
            const std::string error = MCGameFolder::Remember(userFolder, installed);
#endif

            if (!error.empty())
            {
                SDL_Log("Game folder not remembered: %s", error.c_str());
            }

            return MCGameFound{.Folder = installed};
        }

        if (playsRemembered())
        {
            return MCGameFound{.Folder = remembered};
        }

        const MCGameFolder::MCFound found = MCGameFolder::FindInUsualPlaces();
        std::filesystem::path chosen = choose ? std::filesystem::path() : found.Only();

#ifdef __linux__
        if (!chosen.empty())
        {
            return MCGameFound{.Folder = std::move(chosen), .RememberOnceRead = true};
        }
#endif

        if (chosen.empty())
        {
            // Port-only (Redux HD): the setup's install with no game (0.9.0's setup over a deleted folder skipped its
            // questions) is offered the game's download too.
            const std::filesystem::path install = MCGameFolder::InstallFolder();
            MCGameFolder::MCAskOptions question;
#ifdef _WIN32
            const bool offersDownload =
                contentUpdates && MCGameFolder::OffersDownload(*MakeDisk(), install, MCSetupNames);
#elif defined(__linux__)
            // There's no setup to own the folder, nor to run again: it's the game's own, kept for the download, which goes
            // on where one stopped and gets what an install there has lost.
            const bool offersDownload = contentUpdates && !install.empty() &&
                                        (!MCGameFolder::HasGameData(install) || AwaitsInstall(install, contentUpdates));
            question = LinuxQuestion(install, offersDownload, contentUpdates, log, window);
#else
            const bool offersDownload = false;
#endif
            auto asked = MCGameFolder::Ask(
                found.Installs, offersDownload ? MCOptionalRef<const std::filesystem::path>(install) : std::nullopt,
                question);

            if (!asked)
            {
                return std::unexpected(std::move(asked.error()));
            }

            if (asked->empty())
            {
                return MCGameFound();
            }

            // The download chosen: the game's data, the setup's answer without HD (HD OPTIONS gets it), which the
            // start then downloads as a first start does. (Linux: one begun or installed before keeps its answers, and a
            // game put in the folder since, and picked, is played as it is.)
            if (offersDownload && *asked == install)
            {
                const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
#ifdef __linux__
                const auto answered = MCGameFolder::BeginDownload(*disk, install);
#else
                const auto answered =
                    MCContentUpdater::SetupInstallOf(*disk, install) != MCContentUpdater::MCSetupInstall::Kept
                        ? MCContentUpdater::Choose(*disk, install, {})
                        : std::expected<void, std::string>();
#endif

                if (!answered)
                {
                    return std::unexpected(std::format("The game's download can't start: {}", answered.error()));
                }
            }

            chosen = std::move(*asked);
        }

        // Not remembering only means searching (or asking) again next time.
        if (const std::string error = MCGameFolder::Remember(userFolder, chosen); !error.empty())
        {
            SDL_Log("Game folder not remembered: %s", error.c_str());
        }

        return MCGameFound{.Folder = std::move(chosen)};
    }

    /// <summary>
    /// Port-only (Redux HD): runs the map command by the map editor beside the game (on a Mac, in its app), whose code it
    /// is, with this command line's words after the program and this program's input and output.
    /// </summary>
    int RunMapCommand()
    {
#if defined(__APPLE__)
        const std::filesystem::path editor = MCEditorApp::EditorFor(MCProgramPath());
#elif defined(_WIN32)
        const std::filesystem::path editor = MCProgramPath().parent_path() / MCProgramSwap::EditorName;
#else
        const std::filesystem::path editor = MCProgramPath().parent_path() / "MCEditor";
#endif
        const std::expected<int, uint32_t> ended = MCConsole::RunInPlace(editor);

        if (!ended.has_value())
        {
            Report(std::format("{} runs {} and {}, and it couldn't be started (error {}).",
                               MCFileSystem::ToUtf8(editor.filename()), MAP_COMMAND_OPTION, MOD_COMMAND_OPTION,
                               ended.error()),
                   true);
            return MAP_COMMAND_NOT_RUN;
        }

        return *ended;
    }

    /// <summary>The launch options in <paramref name="arguments"/> (the program's name first, as main gets them).</summary>
    std::expected<MCLaunchOptions, std::string> ParseArguments(std::span<const std::string_view> arguments)
    {
        MCLaunchOptions options;

        for (size_t i = 1; i < arguments.size(); i++)
        {
            const std::string_view arg = arguments[i];

            if (arg == "--data" || arg == "-d" || arg == "--user" || arg == ReportOption)
            {
                if (i + 1 >= arguments.size())
                {
                    return std::unexpected(std::format("{} needs a {}", arg, arg == ReportOption ? "file" : "folder"));
                }

                std::filesystem::path& path = arg == ReportOption ? options.ReportFile
                                              : arg == "--user"   ? options.UserFolder
                                                                  : options.DataFolder;
                path = MCFileSystem::FromUtf8(arguments[++i]);
            }
            else if (arg == MCFanCampaign::Option)
            {
                if (i + 1 >= arguments.size())
                {
                    return std::unexpected(std::format("{} needs a campaign's id", arg));
                }

                options.Campaign = arguments[++i];
            }
            else if (arg == RemoveContentOption)
            {
                options.RemoveContent = true;
            }
            else if (arg == EvenIfRunningOption)
            {
                options.EvenIfRunning = true;
            }
            else if (arg == GetContentOption)
            {
                options.GetContent = true;
            }
            else if (arg == OpenUpdateOption)
            {
                options.OpenUpdate = true;
            }
            else if (arg == "--help" || arg == "-h")
            {
                return std::unexpected(std::string());
            }
            else
            {
                if (!options.GameCommandLine.empty())
                {
                    options.GameCommandLine += ' ';
                }

                const bool hasSpace = arg.find(' ') != std::string_view::npos;

                if (hasSpace)
                {
                    options.GameCommandLine += '"';
                }

                options.GameCommandLine += arg;

                if (hasSpace)
                {
                    options.GameCommandLine += '"';
                }
            }
        }

        if (options.UserFolder.empty())
        {
            auto player = MCGameFolder::PlayerFolder();

            if (!player)
            {
                return std::unexpected(player.error());
            }

            options.UserFolder = std::move(*player);
        }

        // A match a launcher starts (hosted or joined from the start) in a user folder of its own keeps the player's
        // own settings; the launcher's folder keeps the rest (saves, notes, the black box).
        else if (StartsInLobby(options.GameCommandLine))
        {
            std::error_code error;

            if (auto player = MCGameFolder::PlayerFolder(); !player)
            {
                SDL_Log("Settings: the launcher's (%s)", player.error().c_str());
            }
            else if (!std::filesystem::equivalent(*player, options.UserFolder, error))
            {
                options.SettingsFolder = std::move(*player);
            }
        }

        return options;
    }

    /// <summary>
    /// The release's host for the game's own updater over https, GitHub's latest release behind it for the key list and
    /// release.json, or none when this build's addresses are unusable (logged).
    /// </summary>
    std::unique_ptr<MCContentStage::MCSource> MakeContentSource()
    {
        auto source =
            MCHttpSource::Make(MCReleaseHosts::Downloads, MCMakeHttpGet, {}, {}, MCReleaseHosts::LatestRelease);

        if (!source)
        {
            SDL_Log("Updates: %s", source.error().c_str());
            return nullptr;
        }

        return std::move(*source);
    }

    /// <summary>The root keys the build carries (MCReleaseHosts::RootKeys).</summary>
    std::vector<MCSignedFile::MCPublicKey> BuildRootKeys()
    {
        std::vector<MCSignedFile::MCPublicKey> keys;

        for (const std::string_view text : MCReleaseHosts::RootKeys)
        {
            if (const std::optional<MCSignedFile::MCPublicKey> key = MCSignedFile::KeyFromBase64(text))
            {
                keys.push_back(*key);
            }
            else
            {
                SDL_Log("Updates: the root key \"%.*s\" isn't a key", static_cast<int>(text.size()), text.data());
            }
        }

        return keys;
    }

    /// <summary>
    /// This machine, for the HD art it takes by default: its memory and its card of its own (its GPU's BC7 is told as
    /// the GPU starts: MCUpdater::SetGpuSamplesBc7).
    /// </summary>
    MCContentUpdater::MCMachine ThisMachine()
    {
        // Looked at once a run: the start and the updater each make the setup.
        static const MCContentUpdater::MCMachine machine = []
        {
            constexpr uint64_t BytesPerMegabyte = uint64_t{1} << 20;
            const MCContentUpdater::MCMachine found{
                .MemoryBytes = static_cast<uint64_t>(std::max(SDL_GetSystemRAM(), 0)) * BytesPerMegabyte,
                .CardBytes = MCOwnCardBytes()};
            const std::string card = found.CardBytes
                                         ? std::format("a card of {} MB", *found.CardBytes / BytesPerMegabyte)
                                         : std::string("no card of its own");
            SDL_Log("Updates: %llu MB of memory, %s: the machine's HD art is the %s set",
                    static_cast<unsigned long long>(found.MemoryBytes / BytesPerMegabyte), card.c_str(),
                    MCContentUpdater::Takes2x(found) ? "2x" : "full");
            return found;
        }();
        return machine;
    }

    /// <summary>The copy and the build, for the game's own updater for the content.</summary>
    MCContentUpdater::MCSetup ContentSetup(const MCLaunchOptions& options,
                                           std::vector<MCSignedFile::MCPublicKey> rootKeys)
    {
        MCContentUpdater::MCSetup setup{.GameFolder = options.DataFolder,
                                        .UserFolder = options.UserFolder,
                                        .RootKeys = std::move(rootKeys),
                                        .LowestKeyListIssue = MCReleaseHosts::LowestKeyListIssue,
                                        .Platform = std::string(ReleasePlatform),
                                        .RunningBuild = MC_VERSION_BUILD,
                                        .RunningVersion = MC_VERSION_SHOWN,
                                        .Machine = ThisMachine()};
#ifdef _WIN32
        setup.SetupOwns = MCSetupOwns;
#endif
        return setup;
    }

#ifdef _WIN32
    /// <summary>What Windows does for the program's updates: the setup judged and started (MCSetupRun.h).</summary>
    MCSetupBackend::MCPlatform SetupPlatform()
    {
        return {.Runnable = MCSetupRunnable,
                .Start = MCStartSetup,
                .Quit = nullptr,
                .ShowVersion = MCShowInstalledVersion,
                .SetupOwns = MCSetupOwns};
    }

    /// <summary>What the player is told of a program update that can neither finish nor be undone.</summary>
    constexpr std::string_view StuckSwapFormat =
        "The last update of Redux HD didn't finish, and couldn't be undone ({}).";
    /// <summary>
    /// What the player is told where that left the other version's program in the folder (finished by the old one, or put
    /// back by the new one), and this one can't start it.
    /// </summary>
    constexpr std::string_view SwapEnded =
        "The last update of Redux HD had stopped midway. Start the game again to play.";

    /// <summary>
    /// At a start, under the staging lock (another copy holding it is swapping: it finishes its own): a program update
    /// stopped midway finished or put back, or with none, what earlier ones set aside cleared (update/MCProgramSwap.h).
    /// </summary>
    /// <returns>Whether the program in the folder is now the other version's, its files too: the game starts again.</returns>
    bool RecoverProgramSwap(const std::filesystem::path& gameFolder)
    {
        const std::unique_ptr<MCUpdateLock> staging = MCUpdateLock::Open(gameFolder, MCUpdateLock::StagingLock);

        if (staging == nullptr || !staging->TryExclusive())
        {
            return false;
        }

        const MCProgramSwap::MCResult recovered = MCProgramSwap::Recover(*MakeDisk(), gameFolder, MC_VERSION_BUILD,
                                                                         MCSetupBackend::SwapPlatform(SetupPlatform()));

        if (recovered.Outcome == MCProgramSwap::MCOutcome::Stuck)
        {
            // The game may be a mix of two versions: the player is told, and plays on as it is.
            SDL_Log("Updates: the program update stopped midway is left as it is (%s): the setup repairs it",
                    recovered.Error.c_str());
            Report(MCWithRepair(std::format(StuckSwapFormat, recovered.Error)), true);
        }

        return recovered.StartAgain;
    }
#endif

#ifndef __APPLE__
    /// <summary>The folder a program is hosted in (the fork's releases), over https.</summary>
    std::expected<std::unique_ptr<MCContentStage::MCSource>, std::string> MakeProgramSource(std::string_view folder)
    {
        return MCHttpSource::Make(folder, MCMakeHttpGet);
    }
#endif

#ifdef __linux__
    /// <summary>
    /// RESTART, the last thing the game does: this process becomes <paramref name="appImage"/>, the file it started from
    /// (the new version, where an update put it there), or its own program where it runs from none (a developer's build),
    /// with this start's <paramref name="arguments"/> and <paramref name="added"/>. The copy this one was
    /// <paramref name="unpacked"/> into goes first. It returns only when that couldn't be started, why in the log and the
    /// player told.
    /// </summary>
    void StartAgain(const std::expected<MCAppImage::MCFile, std::string>& appImage,
                    MCAppImage::MCUnpackedCopy& unpacked, std::span<const std::string> arguments,
                    std::span<const std::string> added)
    {
        // Asked first: starting again closes everything open.
        const std::string notStarted = MCAppImageBackend::NotStartedText(MCUpdater::Status());
        // What's written to a file standing in for the terminal would be lost with this program.
        std::fflush(nullptr);
        unpacked.Clear();
        static_cast<void>(MCAppImage::StartAgain(appImage ? appImage->Path : MCProgramPath(),
                                                 appImage && appImage->Unpacked, arguments, added));
        ReportStop(notStarted);
    }
#endif

    /// <summary>
    /// The start's content step (MCContentAtStart.h) for the copy in <paramref name="options"/>, its windows copying
    /// <paramref name="log"/> for the player who asks (MCFirstStart::MCCopyKeys); where they're painted
    /// (<see cref="PaintsStart"/>), all in <paramref name="window"/>.
    /// </summary>
    MCContentAtStart::MCStart StartFor(const MCLaunchOptions& options,
                                       const std::vector<MCSignedFile::MCPublicKey>& rootKeys,
                                       const MCFirstStart::MCStartLog& log, MCFirstStart::MCKeptWindow& window)
    {
        return {.GameFolder = options.DataFolder,
                .RunningBuild = MC_VERSION_BUILD,
                .Content = rootKeys.empty() ? std::nullopt : std::optional(ContentSetup(options, rootKeys)),
                .Source = MakeContentSource,
                .LowestContentRelease = LowestContentRelease,
#ifdef __linux__
                // Linux's question offers it: there's no setup to run again.
                .NoSetup = true,
#endif
                .Window = {.Log = log,
                           .Painted = PaintsStart,
                           .Kept = PaintsStart ? MCOptionalRef<MCFirstStart::MCKeptWindow>(window) : std::nullopt},
#ifdef __linux__
                .Tell = [](const std::string& why) { ReportEarlyStop(why); }
#endif
        };
    }

    /// <summary>
    /// --get-content: the content a first start gets, for the install folder or the --data folder, in its window, holding
    /// the game's lock as a start does (MCContentAtStart::GetContentOnly); the game doesn't start. The Windows setup runs
    /// it as its last step, so the download happens during the install.
    /// </summary>
    /// <returns>The exit code: 0 once the content is in place or none is needed, 1 when the player quit or it failed.</returns>
    int GetContent(MCLaunchOptions options)
    {
        if (options.DataFolder.empty())
        {
            options.DataFolder = MCGameFolder::InstallFolder();
        }

        if (options.DataFolder.empty())
        {
            SDL_Log("Getting the content: there's no install folder");
            return 1;
        }

        const MCFirstStart::MCStartLog log;
        MCFirstStart::MCKeptWindow window;
        const std::vector<MCSignedFile::MCPublicKey> rootKeys = BuildRootKeys();

#ifdef __linux__
        // No setup made the folder: a new download goes only where the question's would, looked at before the lock is made
        // in it.
        if (!rootKeys.empty())
        {
            const auto begun = MCGameFolder::BeginDownload(*MakeDisk(), options.DataFolder);

            if (!begun)
            {
                SDL_Log("Getting the content: %s", begun.error().c_str());
                return 1;
            }

            if (!*begun)
            {
                SDL_Log("Getting the content: %s is a copy of the player's own, which gets none",
                        MCFileSystem::ToUtf8(options.DataFolder).c_str());
                return 0;
            }
        }
#endif

        const std::unique_ptr<MCUpdateLock> gameLock =
            rootKeys.empty() ? nullptr : MCUpdateLock::Open(options.DataFolder, MCUpdateLock::GameLock);
        SDL_Log("Getting the content for %s", MCFileSystem::ToUtf8(options.DataFolder).c_str());
        return MCContentAtStart::GetContentOnly(StartFor(options, rootKeys, log, window),
                                                gameLock != nullptr ? MCOptionalRef<MCUpdateLock>(*gameLock)
                                                                    : std::nullopt);
    }

    /// <summary>
    /// --remove-content: the game's content goes from the install folder, or the --data folder (update/MCContentRemoval.h).
    /// The uninstaller runs it hidden, so it asks nothing and tells only a terminal it was started from, and the
    /// --report file, where a failure's reason goes (the uninstaller shows it, and stops).
    /// </summary>
    /// <returns>The exit code: ContentRemovedCode once removed, CopyRunningCode when another copy kept it from
    /// starting, else ContentNotRemovedCode.</returns>
    int RemoveContent(const MCLaunchOptions& options)
    {
        const std::filesystem::path folder =
            options.DataFolder.empty() ? MCGameFolder::InstallFolder() : options.DataFolder;
        std::expected<MCContentRemoval::MCRemoved, MCContentRemoval::MCRemovalError> removed =
            std::unexpected(MCContentRemoval::MCRemovalError{.Reason = "there's no install folder"});

        if (!folder.empty())
        {
            removed = MCContentRemoval::Remove(*MakeDisk(), folder, MCContentRemoval::GameWait,
                                               options.EvenIfRunning ? MCContentRemoval::MCRunningCopies::RemoveAnyway
                                                                     : MCContentRemoval::MCRunningCopies::WaitFor);
        }

        const std::string told = removed
                                     ? std::format("Removed {} of the game's files from {}; {} left as the player's",
                                                   removed->Removed, MCFileSystem::ToUtf8(folder), removed->Kept)
                                     : std::format("The game's files weren't all removed from {}: {}",
                                                   MCFileSystem::ToUtf8(folder), removed.error().Reason);
        SDL_Log("%s", told.c_str());

        if (MCConsole::HasOutput())
        {
            (removed ? std::cout : std::cerr) << told << "\n";
        }

        if (!removed && !options.ReportFile.empty())
        {
            std::ofstream report(options.ReportFile, std::ios::binary | std::ios::trunc);
            report << removed.error().Reason << "\n";

            if (!report)
            {
                SDL_Log("Removing the content: its report can't be written to %s",
                        MCFileSystem::ToUtf8(options.ReportFile).c_str());
            }
        }

        if (removed)
        {
            return ContentRemovedCode;
        }

        return removed.error().CopyRunning ? CopyRunningCode : ContentNotRemovedCode;
    }

    /// <summary>Crash reporter: where the ABL interpreter was (module, routine, source line, code position).</summary>
    void ReportAblState()
    {
        const std::shared_ptr<MCAblRuntime> abl = AblRuntime();

        if (abl == nullptr)
        {
            std::fprintf(stderr, "ABL: not running\n");
            return;
        }

        const std::shared_ptr<MCAblModule> module = abl->CurrentModule();
        std::fprintf(stderr, "ABL: module %s (handle %d)\n", module != nullptr ? module->Name().c_str() : "(none)",
                     abl->CurrentModuleHandle());

        if (const MCAblSymbolId routineId = abl->CurrentRoutine(); routineId != MCAblSymbolId::None)
        {
            const MCAblSymbol& routine = abl->Symbol(routineId);
            std::fprintf(stderr, "ABL: routine %s, code segment %d, code position +%d, statement start +%d\n",
                         routine.Name.c_str(), std::to_underlying(routine.Defn.Info.Routine.CodeSegment),
                         abl->CodePosition(), abl->StatementStart());
        }

        std::fprintf(stderr, "ABL: line %d of %s, statement %d, call depth %d\n", abl->LineNumber(),
                     module != nullptr ? std::string(abl->FileName()).c_str() : "?", abl->StatementCount(),
                     abl->CallDepth());
    }

    /// <summary>
    /// MechCommander Online in the game (SPEC-mco-rooms.md): this copy as MCO's client, its sign-in kept in the user
    /// folder, its matches over MCO's relay checked by this computer's trust, the room's data fingerprinted as MCO's
    /// launcher does (the game's data overlaid by the user folder's).
    /// </summary>
    void SetupMco(const MCLaunchOptions& options)
    {
        // Port-only (Redux HD): the switch's kept rooms part read now, never in INTERNET's frame: also when MCO can't
        // be in the game, as our service's list still says the switch (MCMcoSwitch::Heard asks RoomsOn).
        MCMcoSwitch::Load();
        auto client = MCMcoThisClient(options.UserFolder);

        if (!client)
        {
            SDL_Log("MechCommander Online isn't in this game: %s", client.error().c_str());
            return;
        }

        const std::shared_ptr<const MCTlsLink::MCTrust> trust = MCMakeSystemTrust();
        // Port-only (Redux HD): the game's quit ends a relay's connection or handshake under way (MCMcoSetup::Quit).
        const auto quit = std::make_shared<std::atomic<bool>>(false);
        MCMcoRooms::Setup({.Get = MCMakeHttpGet,
                           .Client = std::move(*client),
                           .Keys = std::make_shared<MCMcoKeysFile>(options.UserFolder),
                           .Dial =
                               [trust, quit](const MCMcoApi::MCMatch& match)
                           {
                               return MCMcoBridge::TlsDial({.Host = match.RelayHost,
                                                            .Port = match.RelayPort,
                                                            .TimeoutMs = MCMcoBridge::RelayConnectMs,
                                                            .Trust = std::cref(*trust),
                                                            .Quit = quit});
                           },
                           .Content = [game = options.DataFolder, user = options.UserFolder]
                           { return MCMcoContent::Fingerprint(game, user); },
                           .HdBuild = std::string(MCMcoApi::HdBuildPrefix) + MC_VERSION,
                           .Quit = quit});
    }
}

#ifdef _WIN32
// Windows hands main the command line in the ANSI code page, which can't spell every folder; wmain gets it whole.
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
    MCConsole::AttachParent();
    const auto allocator = MCInitializeAllocator();

#ifdef __linux__
    // Before a thread, or SDL, reads the variables.
    MCSteamVariables::TakeOut();
    // An AppImage that was unpacked to start leaves nothing in the temporary folder, however main ends.
    MCAppImage::MCUnpackedCopy unpacked(MCProgramPath());

    // An update's try of the AppImage it downloaded (MCAppImage::Try): it runs here, and says which build it is. Whatever
    // fails, nothing is shown: the game that tries it waits, and no one is there to answer.
    if (argc > 1 && argv[1] == MCAppImage::StartsSwitch)
    {
        if (!allocator)
        {
            std::cerr << allocator.error() << "\n";
            return EXIT_FAILURE;
        }

        std::cout << MCAppImage::StartsText(MC_VERSION_BUILD) << std::flush;
        return std::cout ? EXIT_SUCCESS : EXIT_FAILURE;
    }
#endif

    if (!allocator)
    {
        ReportEarlyStop(allocator.error());
        return 1;
    }

#ifdef __linux__
    // The file this copy started from, looked at before it can be moved or replaced: for RESTART, and for updates.
    const auto appImage = MCAppImage::Of(MCProgramPath());
    const auto updatable = MCAppImage::Running(MCProgramPath());
#endif

    MCCrashTrace::Install();
    MCCrashTrace::SetReporter(ReportAblState);
    MCCrashTrace::SetBoxAsk(MCShowsStopBox);
    std::vector<std::string> utf8Arguments;

    for (int i = 0; i < argc; i++)
    {
        // A path converts the wide argument to UTF-8; on other systems it is UTF-8 already.
        utf8Arguments.push_back(MCFileSystem::ToUtf8(std::filesystem::path(argv[i])));
    }

    const std::vector<std::string_view> arguments(utf8Arguments.begin(), utf8Arguments.end());

    // Wherever it stands: --data may come before it.
    if (std::ranges::contains(arguments, MAP_COMMAND_OPTION) || std::ranges::contains(arguments, MOD_COMMAND_OPTION))
    {
        return RunMapCommand();
    }

    // Port-only: as many files open as the system lets the game have, before any opens (MCFastFileSet).
    MCFileSystem::RaiseOpenFileLimit();

    if (arguments.size() > 1 && arguments[1] == MCIceTrial::Option)
    {
        return MCIceTrial::Run(std::span(arguments).subspan(2));
    }

    if (arguments.size() > 1 && arguments[1] == MCMcoProbe::Option)
    {
        return MCMcoProbe::Run(std::span(arguments).subspan(2));
    }

    // Port-only (Redux HD): the map command's play (MCEditor/MapCommandPlay.cpp) starts the game so.
    if (arguments.size() > 1 && arguments[1] == MCTrialAsked::Option)
    {
        MCCrashTrace::KeepNoFiles();
        return MCMapTrial::Run(std::span(arguments).subspan(2));
    }

    auto options = ParseArguments(arguments);

    if (!options)
    {
        if (options.error().empty())
        {
            Report(std::string(UsageText), false);
            return 0;
        }

        ReportEarlyStop(options.error(), UsageText);
        return 1;
    }

    if (options->RemoveContent)
    {
        return RemoveContent(*options);
    }

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS))
    {
        ReportEarlyStop(std::format("SDL_Init failed: {}", SDL_GetError()));
        return 1;
    }

    if (options->GetContent)
    {
        const int result = GetContent(*options);
        SDL_Quit();
        return result;
    }

#ifndef _WIN32
    // Without its menus' files the game has nothing to show: it says so before anything is asked or opens. (On Windows
    // once a program update stopped midway is finished, below: it may be part way through them.)
    if (!MenusLoad())
    {
        SDL_Quit();
        return 1;
    }
#endif

    // A start with no command line after a lobby's game restarted into an update (Sparkle starts the new version with
    // none): the rejoin note's words, so it joins or hosts the room again (network/MCRejoinNote.h).
    if (options->GameCommandLine.empty())
    {
        if (std::optional<std::string> rejoin =
                MCRejoinNote::TakeAtStart(options->UserFolder, MC_VERSION_BUILD, MCRejoinNote::Now()))
        {
            options->GameCommandLine = std::move(*rejoin);
        }
    }
    else if (StartsInLobby(options->GameCommandLine))
    {
        MCRejoinNote::Discard(options->UserFolder);
    }

    // Port-only (SPEC-menus.md's "The intro movies"): a start the game made itself (RESTART) skips the intro movies.
    const bool restarted = MCIntroNote::TakeAtStart(options->UserFolder, MCRejoinNote::Now());
    // --open-update asks for UPDATE once: a RESTART into an update starts the game with the same words, its intro note or
    // its rejoin note (taken above) saying so. A lobby's game plays.
    const bool opensUpdate = options->OpenUpdate && !restarted && !StartsInLobby(options->GameCommandLine);
    MCIntroNote::SkipIntro = restarted || opensUpdate;
    MCMainMenuScreen::OpensUpdate = opensUpdate;

    // A build that updates its content carries the root keys.
    std::vector<MCSignedFile::MCPublicKey> rootKeys = BuildRootKeys();
    const bool contentUpdates = !rootKeys.empty();
    // The start's painted window, closed before the game's own opens, before what a message box says, and before SDL ends.
    MCFirstStart::MCKeptWindow startWindow;
    // The start's log, kept until the game opens, for its windows to copy (the game keeps none on Windows).
    MCFirstStart::MCStartLog startLog;
    const auto gameFound =
        FindGameData(options->DataFolder, options->UserFolder, contentUpdates, startLog, startWindow);

    if (!gameFound || gameFound->Folder.empty())
    {
        startWindow.Close();

        if (!gameFound)
        {
            ReportEarlyStop(gameFound.error(), UsageText);
        }

        SDL_Quit();
        return gameFound ? 0 : 1;
    }

    const std::filesystem::path& dataFolder = gameFound->Folder;

    // A launcher's match (--data its own copy, hosting or joining) plays the program's install: its game, HD and
    // updates; the launcher's folder gives only its maps and mods, and nothing is written into it. The folder found is
    // --data's only when it's the one --data named (not the current folder found in its place).
    const bool named = !options->DataFolder.empty() && dataFolder == options->DataFolder;
    const MCGameFolder::MCPlayed played =
        MCGameFolder::Played(*MakeDisk(), dataFolder, named, options->GameCommandLine, MCGameFolder::InstallFolder());
    options->DataFolder = played.Game;
    // The game folder takes updates: in a build that updates its content, unless it's a launcher's copy played as it is.
    const bool updates = contentUpdates && played.Updates;
#ifdef _WIN32
    // What the game starts may end with it (a lobby's job): then no RESTART, and no setup is started.
    const bool canStart = MCStartedOutlive() != MCOutlives::No;
    MCUpdater::SetCanStartAgain(canStart);

    if (!canStart)
    {
        SDL_Log("Updates: the game runs in a job that ends what it starts as it exits: no restart, no setup");
    }

    // A program update stopped midway is finished (or put back); then one armed before the game last ended and never
    // run (a crash) installs first, with its content. Finished by the old program, or put back by the new one, the other
    // starts: its menus' files aren't this one's.
    if (updates && RecoverProgramSwap(options->DataFolder))
    {
        if (!canStart || !MCStartAgain(utf8Arguments))
        {
            Report(std::string(SwapEnded), false);
        }

        SDL_Quit();
        return 0;
    }

    if (updates && MCSetupBackend::RunLeftOver(options->DataFolder, MC_VERSION_BUILD, SetupPlatform(), canStart))
    {
        SDL_Quit();
        return 0;
    }

    // Without its menus' files the game has nothing to show: it says so before anything opens.
    if (!MenusLoad())
    {
        SDL_Quit();
        return 1;
    }
#endif

    // A build that updates its content holds the game's lock for its run, so no other copy swaps an update in under
    // it (update/MCUpdateLock.h); one that doesn't, or a launcher's copy played as it is, leaves the folder as it is.
    std::unique_ptr<MCUpdateLock> gameLock =
        updates ? MCUpdateLock::Open(options->DataFolder, MCUpdateLock::GameLock) : nullptr;
    const MCOptionalRef<MCUpdateLock> heldLock =
        gameLock != nullptr ? MCOptionalRef<MCUpdateLock>(*gameLock) : std::nullopt;
    const MCContentAtStart::MCStart start = StartFor(*options, rootKeys, startLog, startWindow);

    if (played.Updates && !MCContentAtStart::SwapStaged(start, options->GameCommandLine, heldLock))
    {
        startWindow.Close();
        SDL_Quit();
        return 1;
    }

    // The installed record, read once the swap is done, for what the start must get first and the build's defaults
    // (one that can't be read asks for nothing: the updater says why).
    auto installed = updates ? MCInstalled::Read(*MakeDisk(), options->DataFolder)
                             : std::expected<MCInstalled::MCRecord, std::string>();

    if (!installed)
    {
        SDL_Log("Updates: %s", installed.error().c_str());
    }
    else if (updates)
    {
        // The content the game can't play without comes first (the art a program installed alone came for doesn't: the
        // updater downloads it once the game is open). The player who quit leaves cleanly; the next start carries on.
        const MCContentAtStart::MCOutcome got =
            MCContentAtStart::BeforeOpening(start, options->GameCommandLine, heldLock, *installed);
        startWindow.Close();

        if (got != MCContentAtStart::MCOutcome::Play)
        {
            SDL_Quit();
            return got == MCContentAtStart::MCOutcome::Quit ? 0 : 1;
        }

        // The release's own copy of a match's data, filled from the game folder (update/MCReleaseCopy.h), from the
        // record as the content's step left it: by one copy of the game at a time, the others leaving it to that one.
        const std::unique_ptr<MCUpdateLock> fillLock = MCUpdateLock::Open(options->DataFolder, MCReleaseCopy::FillLock);

        if (fillLock == nullptr || !fillLock->TryExclusive())
        {
            SDL_Log("Release copy: another copy of the game is filling it");
        }
        else if (const auto now = MCInstalled::Read(*MakeDisk(), options->DataFolder); !now)
        {
            SDL_Log("Release copy: %s", now.error().c_str());
        }
        else if (const auto synced = MCReleaseCopy::Sync(*MakeDisk(), options->DataFolder, *now); !synced)
        {
            SDL_Log("Release copy: %s: a match reads the game folder", synced.error().c_str());
        }
        else if (synced->Held != 0)
        {
            SDL_Log("Release copy: %zu files, %zu filled, %zu hashed, %zu lacking", synced->Held, synced->Filled,
                    synced->Hashed, synced->Lacking.size());
        }
    }

    startWindow.Close();
    startLog.Stop();
    MCFileSystem::SetGameRoot(options->DataFolder);
    MCFileSystem::SetUserRoot(options->UserFolder);
    MCFileSystem::SetLauncherRoot(played.Launcher);
    SDL_Log("Game data: %s", MCFileSystem::ToUtf8(options->DataFolder).c_str());
    SDL_Log("User data: %s", MCFileSystem::ToUtf8(options->UserFolder).c_str());

#if defined(__APPLE__)
    // Port-only (Redux HD): the map editor, which comes in the game's app, to open beside it.
    if (const std::filesystem::path app = MCGameFolder::AppBundle(); !app.empty())
    {
        if (const auto linked = MCEditorApp::LinkBeside(app, options->UserFolder); !linked)
        {
            SDL_Log("Map editor: no link to it beside the game: %s", linked.error().c_str());
        }
        else if (*linked)
        {
            SDL_Log("Map editor: linked beside the game");
        }
    }
#endif

    if (!played.Launcher.empty())
    {
        SDL_Log("Maps and mods: the launcher's too, in %s", MCFileSystem::ToUtf8(played.Launcher).c_str());
    }

    // Port-only (Redux HD): the maps in the game folder's Maps folder, there for the game to find before it lists any.
    // While another copy runs its maps stay as they are: each holds their lock for its run.
    const MCAddedMaps::MCPlaces mapPlaces{
        .Game = options->DataFolder, .Launcher = played.Launcher, .User = options->UserFolder};
    const std::unique_ptr<MCUpdateLock> mapsLock =
        MCAddedMaps::HasAny(mapPlaces)
            ? MCUpdateLock::Open(options->UserFolder / MCAddedMaps::UnpackedFolder, MCAddedMaps::LockName)
            : nullptr;
    const bool isAlone = mapsLock != nullptr && mapsLock->TryExclusive();

    if (mapsLock != nullptr && !isAlone)
    {
        // One that is starting too is soon done with them.
        constexpr std::chrono::seconds Longest{10};

        if (!mapsLock->SharedBy(std::chrono::steady_clock::now() + Longest))
        {
            SDL_Log("Added maps: another copy of the game still has their lock");
        }
    }

    MCAddedMaps::MCStarted added = MCAddedMaps::Start(mapPlaces, isAlone);

    if (isAlone && !mapsLock->TryShared())
    {
        SDL_Log("Added maps: their lock can't be kept; another copy of the game may clear them away");
    }

    for (const std::string& note : added.Notes)
    {
        SDL_Log("Added maps: %s", note.c_str());
    }

    MCFileSystem::SetAddedFiles(added.Files);
    MCAddedMaps::SetPlayed(std::move(added.Maps));
    std::map<std::string, std::filesystem::path, std::less<>> addedCampaigns;

    for (MCAddedMaps::MCCampaign& campaign : added.Campaigns)
    {
        addedCampaigns.emplace(std::move(campaign.Id), std::move(campaign.Folder));
    }

    MCFanCampaign::SetAdded(std::move(addedCampaigns));

    if (MCFileSystem::SetSettingsRoot(options->SettingsFolder))
    {
        SDL_Log("Settings: the player's own, in %s", MCFileSystem::ToUtf8(options->SettingsFolder).c_str());
    }

    // Port-only (Redux HD's fan campaigns, SPEC-campaigns.md): the game starts in its own data, or in the campaign
    // --campaign names laid over it, its saves its own. A match a launcher starts always plays the game's own data.
    std::optional<MCFanCampaign::MCPlayed> campaign;

    if (options->Campaign.has_value())
    {
        if (StartsInLobby(options->GameCommandLine))
        {
            SDL_Log("Campaign: a match a launcher starts plays the game's own data, not %s",
                    options->Campaign->c_str());
        }
        else
        {
            campaign = MCFanCampaign::Choose(options->DataFolder, options->UserFolder, *options->Campaign);
        }
    }

    MCFanCampaign::Play(std::move(campaign));
    // Its campaign the one held (the main menu changes the data back to it after MULTIPLAYER and SOLO MISSIONS).
    MCFanCampaign::Hold();
    // The player's mods (SPEC-mods.md): those on are read off the game's thread, for the first start or load with them.
    MCMods::Game().Start();

    // The game folder's own settings and saves show through the user folder; what the original wrote into it from
    // Program Files went to Windows' VirtualStore, so the first start copies that into the user folder.
    if (const std::filesystem::path store = MCGameFolder::VirtualStore(options->DataFolder); !store.empty())
    {
        if (const std::string error = MCGameFolder::CarryOver(store, options->UserFolder); !error.empty())
        {
            SDL_Log("The original's settings and saves weren't all carried over. %s", error.c_str());
        }
    }

    // Personal build: the HD options are on unless PREFS.CFG turns them off, the Mac app updates itself, and a build
    // that names the reports' server sends them once the player has seen what they hold (main/MCTelemetry.h). The snow
    // thins itself on a machine whose frames can't keep up with it (sprite/MCWeatherPace.h). In a build that updates
    // its content, the HD options' looks follow the HD answer: Redux HD's for a copy with HD (the installer's answer,
    // or HD OPTIONS'), the original's without; the gameplay settings, which play rather than look, and the range rings,
    // a view of play, are the personal build's in either.
    const MCInstalled::MCRecord noRecord;
    const MCInstalled::MCRecord& record = installed ? *installed : noRecord;

    UsePersonalGameplay();
    bool hd = !contentUpdates || MCInstalled::Has(record, options->DataFolder, MCContentList::HdSet);
    std::error_code packError;

    // A game folder without HD of its own (a copy of the game --data named outside a launcher's match) played by a
    // Redux HD install's program: the install's HD pack shows (art, sound, movies), and its HD answer sets the looks.
    // The install's lock is held for the run.
    std::optional<MCGameFolder::MCHdInstall> hdInstall;

    if (!std::filesystem::is_directory(MCHdArt::PackFolder(), packError))
    {
        hdInstall = MCGameFolder::HdInstall(*MakeDisk(), options->DataFolder, record, MCGameFolder::InstallFolder());

        if (hdInstall)
        {
            MCHdArt::SetPackFolder(hdInstall->Folder / MCHdArt::DefaultFolder);
            hd = true;
            SDL_Log("HD: the game folder has none; the install's, in %s",
                    MCFileSystem::ToUtf8(hdInstall->Folder).c_str());
        }
    }

    if (hd)
    {
        UseHdByDefault();
    }

    MCWeatherPacing::Follow(true);
#if defined(__APPLE__)
    MCUpdater::SetBackend(MCMakeSparkleBackend());
#elif defined(_WIN32)
    // The program's update goes into the game folder. One run from another folder would stay the old one there, its files
    // left out at every start: with no backend, a newer version is the player's to download (MCOffer::ByHand).
    if (updates && MCGameFolder::HoldsRunning(options->DataFolder, MCGameFolder::InstallFolder()))
    {
        MCUpdater::SetBackend(
            MCSetupBackend::Make(options->DataFolder, MC_VERSION_SHOWN, MakeProgramSource, SetupPlatform()));
    }
    else if (updates)
    {
        SDL_Log(
            "Updates: the program runs from another folder than the game's: a newer one is the player's to download");
    }
#else
    // The AppImage replaces itself, wherever the game is. With no backend, a newer version is the player's to download.
    if (updates && updatable)
    {
        MCUpdater::SetBackend(
            MCAppImageBackend::Make(*updatable, options->DataFolder, MC_VERSION_SHOWN, MakeProgramSource));
    }
    else if (updates)
    {
        SDL_Log("Updates: %s: a newer version is the player's to download", updatable.error().c_str());
    }
#endif

    if (updates)
    {
        // The record as the start read it (after any install it made), not read again.
        MCUpdater::SetContent(ContentSetup(*options, std::move(rootKeys)), MakeContentSource,
                              installed ? MCOptionalRef<const MCInstalled::MCRecord>(*installed) : std::nullopt);
        // Port-only (Redux HD): a fan campaign's package got or removed goes in at once under it (taken exclusive).
        MCUpdater::SetGameLock(heldLock);
    }

    MCTelemetry::SetBackend(MCMakeTelemetryBackend(options->UserFolder));

    // Port-only (Redux HD): a run that ends with no crash of its own recorded is reported too, as the system has it.
    if (MCTelemetry::Available())
    {
        MCTelemetry::StartHeartbeat();
        MCCrashTrace::LetSystemRecord();
    }

    // Each report says the content release the copy plays, and the release due while its art downloads (none without a
    // record).
    MCTelemetry::SetContent(MCTelemetry::ContentOf(*MakeDisk(), options->DataFolder, record, MC_VERSION_BUILD));
    MCBenchmark::SetBuild(MC_VERSION_SHOWN ", commit " MC_VERSION_COMMIT);
    MCMissionSave::SetBuild(MC_VERSION_SHOWN, MC_VERSION_COMMIT);
    AppVersion = MC_VERSION_SHOWN;
    // The HD art frames kept, in memory and on the GPU, by what this machine says it can spare.
    MCMemoryRoom::SetSystem(MCMakeMemorySystem());
#if defined(_WIN32) || defined(__APPLE__)
    // Port-only (Redux HD): a Ctrl whose release never comes let go (platform/MCInput.h).
    MCInput::SetSystemCtrl(MCSystemHoldsCtrl);
#endif
#ifdef _WIN32
    // Port-only (Redux HD): a touchpad's dropped clicks watched for, said once in a battle (iface/MCTouchpadNotice.h).
    MCStartTouchpadWatch();
    // Port-only (Redux HD): Windows 11 asked not to drop them on the battlefield (iface/MCTouchpadTaps.h).
    MCTouchpadTaps::SetSystem(MCLetTouchpadTapsThrough);
    // Port-only (Redux HD): no driver for the graphics card, said once in the menus (logistics/MCDriverNotice.h).
    MCDriverNotice::SetProbe(MCDisplayDriverMissing);
#endif
    MCInternetGame::Setup({.Open = MCOpenWebSocket, .Get = MCMakeHttpGet, .Version = MC_VERSION_SHOWN});
    SetupMco(*options);

    if (gameFound->RememberOnceRead)
    {
        MCSystemConfigRead = [&]
        {
            if (const std::string error = MCGameFolder::RememberFound(options->UserFolder, dataFolder); !error.empty())
            {
                SDL_Log("Game folder not remembered: %s", error.c_str());
            }
        };
    }

    // An internet game's leaving reaches the service before the GUI stops (RunGame ends it, waiting up to this).
    const int result = RunGame(options->GameCommandLine, InternetLeaveWait);

    // Port-only (Redux HD; SPEC-mco-hosting.md's "Seats"): a quit as asked lets go of a seat still held in an MCO room,
    // a moment at most (MCMcoRooms::QuitSeatWait).
    if (result == EXIT_SUCCESS && MCMcoRooms::Available())
    {
        MCMcoRooms::Now().LetSeatGoAtQuit();
    }

    // MechCommander Online's thread ends (a player whose polls stop drops out of its lobby and rooms).
    MCMcoRooms::Release();

    // The threads let go of as their objects went (a socket's finishing its close, a request's stopping) are joined:
    // each ends within its own wait (a socket's close a second at most).
    MCThreadKeeper::Process().JoinAll();
    // The HD art's readers end, each once the read in its hands is done, before the statics they use go.
    MCHdArt::StopReaders();
    // The settings' last save (written off the game's thread, main/MCPrefs.h) is on the disk before the game goes.
    FinishPrefsWrites();
    MCCoopCampaign::FinishKeeping();

    // A clean quit: staging stops (what's staged stays for the next try), and the reports' black box marks the run as
    // ended.
    MCUpdater::Quit();
    MCTelemetry::Quit();
    MCMods::LoadEnds();
    MCTelemetry::SetBackend(nullptr);
    MCMemoryRoom::SetSystem(nullptr);

#ifdef __linux__
    // RESTART, for an update or another change: SDL's window and sound go first, as this process becomes the new copy.
    // Its files close with that, the game's lock among them.
    const bool again = MCUpdater::RestartWanted();
    const std::vector<std::string> runsWords = again ? MCLobbyUpdate::RestartWords() : std::vector<std::string>();
    SDL_Quit();

    if (again)
    {
        StartAgain(appImage, unpacked, utf8Arguments, runsWords);
    }
#else
    // RESTART into an update with no program: the new copy waits for this one's lock, which the system lets go once
    // this process has ended and closed every file it held, then swaps the content in.
    if (MCUpdater::RestartWanted() && MCStartAgain(utf8Arguments, MCLobbyUpdate::RestartWords()))
    {
        static_cast<void>(gameLock.release());
    }

    SDL_Quit();
#endif
    return result;
}
