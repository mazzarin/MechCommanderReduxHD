#include "stdafx.h"
#include "MCContentAtStart.h"
#include "MCGameFolder.h"
#include "gui/MCGuiStartup.h"
#include "main/MCUpdater.h"
#include "platform/MCFileSystem.h"
#include "update/MCContentFolder.h"
#include "update/MCContentPlan.h"
#include "update/MCContentSwap.h"
#include "update/MCSetupBackend.h"
#include "update/MCUpdateDisk.h"
#include "update/MCUpdateLock.h"

namespace
{
    using MCContentAtStart::MCOutcome;
    using MCContentAtStart::MCStart;

    /// <summary>The recovery screen, for an update that stopped partway (<see cref="Recover"/>), and REPAIR's window.</summary>
    constexpr std::string_view RecoveryHeading = "THE UPDATE STOPPED PARTWAY.";
    constexpr std::string_view RecoveryStep = "Close any program using the game's folder, then try again.";
    constexpr std::string_view RepairStep = "Repair downloads any file that's wrong or missing.";
    constexpr std::string_view RepairButton = "REPAIR";
    constexpr std::string_view RepairHeading = "REPAIRING THE GAME";

    /// <summary>The content downloaded, but another copy of the game holds the folder, so it can't go in yet.</summary>
    constexpr std::string_view HeldHeading = "THE GAME'S FILES ARE DOWNLOADED.";
    constexpr std::string_view HeldText = "Another copy of the game is running. Close it, then try again.";

    /// <summary>The starts a swap must fail, for the same or another file in its way, before the player is told.</summary>
    constexpr uint64_t ToldFailedStarts = 3;

    /// <summary>The way on when HD, chosen in the setup, doesn't fit the disk: the game without it.</summary>
    constexpr std::string_view WithoutHdButton = "PLAY WITHOUT HD";

    /// <summary>A step that gets the content from the release's host: the first start's install, or a repair.</summary>
    using MCContentStep = std::expected<void, MCUpdateWork::MCFailure> (*)(const MCContentUpdater::MCSetup&,
                                                                           MCUpdateDisk&, MCContentStage::MCSource&,
                                                                           const MCUpdateWork::MCProgressCallback&);

    /// <summary>
    /// The window's work (MCFirstStart.h): <paramref name="step"/> on the release's host, each byte from it counted for
    /// the window's speed.
    /// </summary>
    MCFirstStart::MCWork ContentWork(const MCStart& start, MCContentStep step)
    {
        // Its own copy of the setup, on the work's thread; its transfer is cancelled when the window is closed.
        return [setup = *start.Content, maker = start.Source,
                step](MCFirstStart::MCProgress& progress,
                      std::stop_token stop) -> std::expected<void, MCUpdateWork::MCFailure>
        {
            const MCUpdateWork::MCWorkSource source(MCUpdateWork::Counted(maker, progress), stop);

            const MCOptionalRef<MCContentStage::MCSource> transfer = source.Get();

            if (!transfer)
            {
                return std::unexpected(MCUpdateWork::MCFailure{.Reason = std::string(MCUpdateWork::NoSourceError)});
            }

            return step(setup, *MakeDisk(), transfer->get(), MCUpdateWork::Reporter(progress, stop));
        };
    }

    /// <summary>Tells the player why the start ends, where no window can (<see cref="MCStart::Tell"/>).</summary>
    void Tell(const MCStart& start, const std::string& why)
    {
        if (start.Tell)
        {
            start.Tell(why);
        }
    }

    /// <summary>
    /// Whether the folder holds a Windows Redux HD, and this program is another system's: its files stay. One that can't
    /// be looked at counts as held, as this system's game uses none of them.
    /// </summary>
    bool WindowsProgramStays(const MCStart& start)
    {
        MCContentFolder folder(start.GameFolder);
        return start.Content && start.Content->Platform != MCReleaseFile::WindowsPlatform &&
               MCContentPlan::HoldsProgram(folder, start.Content->Platform).value_or(true);
    }

    /// <summary>
    /// The recovery screen (SPEC-install-and-updates.md's If it can't finish): an update stopped partway that can
    /// neither finish nor go back, or a repair not done. TRY AGAIN swaps again; REPAIR, in a build that updates its
    /// content (on Linux only in the game's own download, MCGameFolder::HoldsDownload), gives the update up and installs
    /// the release over the files as they are, under the game's lock held exclusive; QUIT ends the game. It asks again
    /// while the files can't be played. While it asks, the game holds no lock, so another copy may finish the update
    /// meanwhile: each answer takes the lock again and looks at the folder as it is then.
    /// </summary>
    /// <returns>Whether the game can play the files now.</returns>
    bool Recover(const MCStart& start, std::string problem, MCOptionalRef<MCUpdateLock> lock)
    {
        std::vector<std::string_view> buttons{MCFirstStart::TryAgainButton};
        const bool repairs =
            start.Content && (!start.NoSetup || MCGameFolder::HoldsDownload(*MakeDisk(), start.GameFolder));

        if (repairs)
        {
            buttons.push_back(RepairButton);
        }

        buttons.push_back(MCFirstStart::QuitButton);

        for (;;)
        {
            // The player may take long to answer: the lock isn't held meanwhile (the editor isn't kept waiting).
            if (lock)
            {
                lock->get().Release();
            }

            SDL_Log("Updates: the game's files can't be played (%s): the recovery screen asks", problem.c_str());
            const std::string text = MCFirstStart::Said(
                std::format("{}.\n\n{}{}", problem, RecoveryStep, repairs ? std::format(" {}", RepairStep) : ""),
                start.Window);
            const auto asked = MCFirstStart::TryAsk(RecoveryHeading, text, buttons, start.Window);

            if (!asked)
            {
                Tell(start, std::format("The game's files can't be played: {}.\n\n{}", problem, RecoveryStep));
                return false;
            }

            const std::optional<size_t> answer = *asked;

            if (!answer || buttons[*answer] == MCFirstStart::QuitButton)
            {
                return false;
            }

            if (buttons[*answer] == RepairButton)
            {
                if (lock && !lock->get().TryExclusive())
                {
                    problem = "another copy of the game is running";
                    continue;
                }

                // Another copy may have finished the update while the player chose: then there's nothing to repair.
                const auto underWay = MCContentSwap::UnderWay(*MakeDisk(), start.GameFolder);

                if (!underWay)
                {
                    problem = underWay.error();
                    continue;
                }

                if (*underWay)
                {
                    const auto repaired =
                        MCFirstStart::Run(RepairHeading, ContentWork(start, MCContentUpdater::Repair), start.Window);

                    if (!repaired)
                    {
                        problem = repaired.error().Reason;
                        continue;
                    }

                    if (!*repaired)
                    {
                        return false;
                    }
                }
            }

            // The swap again, the lock taken exclusive (held already after a repair), then held shared to play.
            const MCContentSwap::MCResult result =
                MCContentSwap::RunAtStart(*MakeDisk(), start.GameFolder, lock, start.RunningBuild, std::nullopt, false,
                                          WindowsProgramStays(start));

            if (result.Outcome != MCContentSwap::MCOutcome::Stuck)
            {
                SDL_Log("Updates: the game's files can be played again");
                return true;
            }

            problem = result.Error;
        }
    }

    /// <summary>
    /// What the start needs of <paramref name="record"/>'s copy's content (MCInstalled::AtStart; <see
    /// cref="MCStart::NoSetup"/>).
    /// </summary>
    MCInstalled::MCStartNeed NeedOf(const MCStart& start, const MCInstalled::MCRecord& record)
    {
        // HD OPTIONS keeps its choice in a copy of the player's own too: only a download begun there goes on.
        if (start.NoSetup && record.Release == 0 && !MCContentUpdater::InstallBegun(*MakeDisk(), start.GameFolder))
        {
            return MCInstalled::MCStartNeed::Nothing;
        }

        // The file itself: an update that waits to go in isn't the game yet.
        if (start.NoSetup && record.Release != 0 && !MCGameFolder::HasGameConfig(start.GameFolder))
        {
            return MCInstalled::MCStartNeed::Needed;
        }

        return MCInstalled::AtStart(*MakeDisk(), start.GameFolder, record, start.RunningBuild,
                                    start.LowestContentRelease);
    }
}

std::optional<MCContentSwap::MCResult> MCContentAtStart::SwapStaged(const MCStart& start, std::string_view commandLine,
                                                                    MCOptionalRef<MCUpdateLock> lock)
{
    std::optional<std::chrono::steady_clock::time_point> deadline;

    if (StartsInLobby(commandLine))
    {
        deadline = std::chrono::steady_clock::now() + start.LobbyTime;
    }

    const bool setupWaits =
        start.Content && MCSetupBackend::Waiting(start.Content->Platform, start.GameFolder, start.RunningBuild);
    const MCContentSwap::MCResult result = MCContentSwap::RunAtStart(
        *MakeDisk(), start.GameFolder, lock, start.RunningBuild, deadline, setupWaits, WindowsProgramStays(start));

    switch (result.Outcome)
    {
        case MCContentSwap::MCOutcome::Nothing:
            break;
        case MCContentSwap::MCOutcome::Swapped:
        {
            SDL_Log("Updates: the staged update is in place");
            break;
        }
        case MCContentSwap::MCOutcome::PutBack:
        {
            SDL_Log("Updates: the staged update waits for the next start (%s)", result.Error.c_str());

            // HD OPTIONS says so: closing that copy (one left out of sight under Wine, say) is the player's to do.
            if (result.CopyRunning)
            {
                MCUpdater::NoteCopyRunningAtStart();
            }
            else if (result.TooLate || result.FailedStarts >= ToldFailedStarts)
            {
                // UPDATE says so: with an update waiting, the updater looks for no other, and nothing else would.
                MCUpdater::NotePutBackAtStart(result.Release, result.TooLate ? std::string() : result.Error);
            }

            break;
        }
        case MCContentSwap::MCOutcome::Disarmed:
        {
            SDL_Log("Updates: the staged update can't go in (%s): the previous files play", result.Error.c_str());
            break;
        }
        case MCContentSwap::MCOutcome::Stuck:
        {
            if (!Recover(start, result.Error, lock))
            {
                return std::nullopt;
            }

            break;
        }
    }

    return result;
}

namespace
{
    /// <summary>
    /// PLAY WITHOUT HD, where the disk hasn't the room for an HD pack the copy doesn't have, but has it for the rest: HD is
    /// no longer chosen (Preferences' GET gets it later), and the game comes alone.
    /// </summary>
    MCFirstStart::MCWayOn WithoutHd(const MCContentUpdater::MCSetup& setup)
    {
        return {.Button = WithoutHdButton,
                .Helps =
                    [&setup](const MCFirstStart::MCFailure& failure)
                {
                    const auto installed = MCInstalled::Read(*MakeDisk(), setup.GameFolder);
                    return failure.Kind == MCUpdateWork::MCFailureKind::DiskFull &&
                           failure.BytesShort <= failure.HdBytes && installed &&
                           !installed->Sets.contains(MCContentList::HdSet);
                },
                .Take =
                    [&setup]
                {
                    const std::unique_ptr<MCUpdateDisk> disk = MakeDisk();
                    const auto installed = MCInstalled::Read(*disk, setup.GameFolder);
                    const auto chosen = installed ? MCContentUpdater::ChooseWithoutHd(setup, *disk, *installed)
                                                  : std::unexpected(installed.error());

                    // Still chosen, the download fails as before and the window asks again.
                    if (!chosen)
                    {
                        SDL_Log("Updates: HD stays chosen: %s", chosen.error().c_str());
                    }
                }};
    }

    /// <summary>Downloads the content in the first start's window, asked about there when it doesn't come.</summary>
    /// <returns>None once it's staged and ready to go in, or how the start's content step ends.</returns>
    std::optional<MCOutcome> Download(const MCStart& start)
    {
        // Content that can't come, or whose window the player closed, ends the start; the next one carries on.
        const MCFirstStart::MCWayOn withoutHd = WithoutHd(*start.Content);
        const std::expected<bool, std::string> done = MCFirstStart::RunAsking(
            MCContentAtStart::GettingHeading, ContentWork(start, MCContentUpdater::Install), start.Window, withoutHd);

        if (!done)
        {
            SDL_Log("Updates: the game's content can't come: %s", done.error().c_str());

            Tell(start, std::format("The game's download can't start: {}.", done.error()));

            return MCOutcome::Failed;
        }

        return *done ? std::nullopt : std::optional(MCOutcome::Quit);
    }

    /// <summary>
    /// The content a start gets in the first start's window (<paramref name="need"/>, MCInstalled::AtStart's), in a
    /// build that updates its content: downloaded, checked and put in place, the window showing the progress; content
    /// that doesn't come is asked about there (TRY AGAIN, QUIT, and PLAY WITHOUT HD where that's what doesn't fit).
    /// <paramref name="record"/> is then the installed record as it is.
    /// </summary>
    MCOutcome GetAtStart(const MCStart& start, std::string_view commandLine, MCOptionalRef<MCUpdateLock> lock,
                         MCInstalled::MCStartNeed need, MCInstalled::MCRecord& record)
    {
        if (!start.Content)
        {
            return MCOutcome::Play;
        }

        // The art due may wait for the next start, but on Linux --get-content, which alone gets it here, answers for it.
        const bool due = need == MCInstalled::MCStartNeed::Due;
        const bool needed = !due || start.NoSetup;
        SDL_Log("Updates: the start gets the game's content%s", due ? ", which its program was installed for" : "");

        // Linux's, downloaded before but kept out by another copy of the game, only has to go in.
        const bool downloaded = start.NoSetup && MCContentSwap::Waiting(*MakeDisk(), start.GameFolder) == true;

        if (!downloaded)
        {
            if (const std::optional<MCOutcome> ended = Download(start); ended)
            {
                return *ended;
            }
        }

        for (;;)
        {
            const std::optional<MCContentSwap::MCResult> swap = MCContentAtStart::SwapStaged(start, commandLine, lock);

            if (!swap)
            {
                return MCOutcome::Failed;
            }

            auto swapped = MCInstalled::Read(*MakeDisk(), start.GameFolder);

            if (!swapped)
            {
                SDL_Log("Updates: %s", swapped.error().c_str());
                return needed ? MCOutcome::Failed : MCOutcome::Play;
            }

            record = std::move(*swapped);

            if (!needed || NeedOf(start, record) < need)
            {
                return MCOutcome::Play;
            }

            // Put back as another copy of the game holds the folder, it goes in once that copy is closed. Any other
            // reason (a staged file lost before it went in) is told as the window tells a failure.
            const bool held = swap->CopyRunning;
            SDL_Log("Updates: the content is downloaded, but %s",
                    held ? "another copy of the game holds the folder" : "it couldn't go in place");
            constexpr std::array<std::string_view, 2> Buttons = {MCFirstStart::TryAgainButton,
                                                                 MCFirstStart::QuitButton};
            const auto asked = MCFirstStart::TryAsk(
                held ? HeldHeading : MCFirstStart::ProblemHeading,
                MCFirstStart::Said(held ? std::string(HeldText) : MCFirstStart::ProblemSentence({}), start.Window),
                Buttons, start.Window);

            // (Elsewhere a question that can't be shown ends the start as QUIT does.)
            if (!asked && start.NoSetup)
            {
                Tell(start, held ? std::string(HeldText) : MCFirstStart::ProblemSentence({}));
                return MCOutcome::Failed;
            }

            const std::optional<size_t> answer = asked.value_or(std::nullopt);

            if (!answer || Buttons[*answer] == MCFirstStart::QuitButton)
            {
                return MCOutcome::Quit;
            }

            // Disarmed, nothing waits to be swapped in: what's missing downloads first.
            if (MCContentSwap::Waiting(*MakeDisk(), start.GameFolder) == false)
            {
                if (const std::optional<MCOutcome> ended = Download(start); ended)
                {
                    return *ended;
                }
            }
        }
    }
}

MCOutcome MCContentAtStart::BeforeOpening(const MCStart& start, std::string_view commandLine,
                                          MCOptionalRef<MCUpdateLock> lock, MCInstalled::MCRecord& record)
{
    switch (NeedOf(start, record))
    {
        case MCInstalled::MCStartNeed::Nothing:
            return MCOutcome::Play;
        case MCInstalled::MCStartNeed::Due:
        {
            // The game plays the art it has meanwhile; its updater's check downloads the release by itself.
            SDL_Log("Updates: the art this program was installed for is due: the game opens, and its updater gets it");
            return MCOutcome::Play;
        }
        case MCInstalled::MCStartNeed::Needed:
            break;
    }

    return GetAtStart(start, commandLine, lock, MCInstalled::MCStartNeed::Needed, record);
}

int MCContentAtStart::GetContentOnly(const MCStart& start, MCOptionalRef<MCUpdateLock> lock)
{
    if (!start.Content)
    {
        SDL_Log("Getting the content: this build updates no content, so there's none to get");
        return 0;
    }

    if (!SwapStaged(start, {}, lock))
    {
        return 1;
    }

    auto installed = MCInstalled::Read(*MakeDisk(), start.GameFolder);

    if (!installed)
    {
        SDL_Log("Getting the content: %s", installed.error().c_str());
        return 1;
    }

    const MCInstalled::MCStartNeed need = NeedOf(start, *installed);

    if (need == MCInstalled::MCStartNeed::Nothing)
    {
        SDL_Log("Getting the content: %s has what it needs", MCFileSystem::ToUtf8(start.GameFolder).c_str());
        return 0;
    }

    const MCOutcome outcome = GetAtStart(start, {}, lock, need, *installed);
    SDL_Log("Getting the content: %s",
            outcome == MCOutcome::Play ? "in place" : "not in place; the next start carries on");
    return outcome == MCOutcome::Play ? 0 : 1;
}
