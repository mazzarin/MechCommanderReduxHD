#pragma once
// Two games, each a process of its own, on the loopback (a LAN match's test, co-op's): their frames paced by the clock,
// or in a mission kept in step with each other's, so both games' battles go on together, the waits for each other, and
// the files they signal by.
#include "MCTest.h"
#include "MCTestGuest.h"
#include "TestGame.h"
#include "gui/MCUpdateDisplay.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "network/MCMultiPlayer.h"
#include "platform/MCFileSystem.h"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>
#include "gui/MCGuiSystem.h"

namespace MCTwoGames
{
    // PROBE, never merge: MC_MATCH_REPORT=<http://127.0.0.1:port>: the match at the clock's pace, the host's game in a shown
    // window with this platform's own reports, sent there.
    inline const char* ProbeServer()
    {
        return std::getenv("MC_MATCH_REPORT");
    }

    /// <summary>Set in the host's game once its own reports are on, and each battle frame's length by this test's clock.</summary>
    inline bool ProbeReports = false;
    inline std::vector<double> ProbeFrames;
    /// <summary>While set, <see cref="StepFrame"/>'s frames are drawn and shown, for a shot of the window.</summary>
    inline bool DrawSteps = false;

    /// <summary>While one lives, frames draw nothing (UpdateDisplay's DrawNothing), set back however its scope ends.</summary>
    struct MCDrawingNothing
    {
        MCDrawingNothing() { DrawNothing = true; }
        ~MCDrawingNothing() { DrawNothing = false; }
        MCDrawingNothing(const MCDrawingNothing&) = delete;
        MCDrawingNothing& operator=(const MCDrawingNothing&) = delete;
    };

    /// <summary>How long a game waits for the other, which boots and loads beside it on a loaded machine.</summary>
    inline const std::chrono::seconds PeerWait{ProbeServer() != nullptr ? 900 : 90};
    /// <summary>The match's seconds in one of the clock's, the same in both games, and the least time a frame takes.</summary>
    inline const float MatchSpeed = ProbeServer() != nullptr ? 1.0f : 4.0f;
    inline constexpr std::chrono::milliseconds LeastFrame{16};

    /// <summary>The guest's: the host's word that its test has ended (none in the host's own game).</summary>
    inline std::filesystem::path HostEnded;

    /// <summary>
    /// The folder where the test's games each say their mission's time (<see cref="KeepInStep"/>), and this game's name
    /// there; none: every frame paced by the clock on the wall.
    /// </summary>
    inline std::filesystem::path StepFolder;
    inline std::string StepName;
    /// <summary>A frame in step: single player's, the game's own fifteenth of a second.</summary>
    inline constexpr float StepFrameSeconds = 1.0f / 15.0f;
    /// <summary>How far in the mission's seconds a game runs ahead of the furthest behind before it waits.</summary>
    inline constexpr float StepAhead = 0.2f;
    /// <summary>
    /// A game whose mission's time hasn't moved for this long on the wall's clock (loading, a dialog, gone) isn't waited
    /// for, and the most a frame waits.
    /// </summary>
    inline constexpr std::chrono::milliseconds StepStalled{500};
    inline constexpr std::chrono::milliseconds StepPoll{1};
    /// <summary>What a game says out of a mission.</summary>
    inline constexpr float OutOfMission = -1.0f;

    /// <summary>
    /// From now on this game's mission frames keep in step with the other games' that say their times in
    /// <paramref name="folder"/>, rather than with the wall's clock: each a single player's frame, as fast as the
    /// slowest game runs them. Out of a mission, frames are paced as before.
    /// </summary>
    inline void KeepInStep(const std::filesystem::path& folder, std::string_view name)
    {
        StepFolder = folder / "steps";
        StepName = name;
        std::filesystem::create_directories(StepFolder);
    }

    /// <summary>This game's mission time, as it says it: <see cref="OutOfMission"/> out of one.</summary>
    inline float StepTime()
    {
        const std::shared_ptr<MCMultiPlayer> game = MultiPlayer();
        return Scenario() != nullptr && game != nullptr && game->InMission ? ScenarioTime : OutOfMission;
    }

    /// <summary>Says <paramref name="time"/> as this game's, whole once it's there.</summary>
    inline void SayStepTime(float time)
    {
        const std::filesystem::path said = StepFolder / StepName;
        std::filesystem::path unfinished = said;
        unfinished += ".part";

        if (!(std::ofstream(unfinished) << time))
        {
            std::cout << std::format("  this game's mission time wasn't written to {}\n",
                                     MCFileSystem::ToUtf8(unfinished));
            return;
        }

        // Another game reading the old one at that moment can hold it on Windows: said again next frame.
        std::error_code error;
        std::filesystem::rename(unfinished, said, error);

        if (error)
        {
            std::cout << std::format("  this game's mission time wasn't put in {}: {}\n", MCFileSystem::ToUtf8(said),
                                     error.message());
        }
    }

    /// <summary>
    /// The mission time of the game furthest behind of the others in a mission whose time has moved lately; none when
    /// none is.
    /// </summary>
    inline std::optional<float> SlowestStepTime()
    {
        struct MCHeard
        {
            float Time = OutOfMission;
            std::chrono::steady_clock::time_point Moved;
        };

        // Each other game's last time and when it last moved on the wall's clock.
        static std::map<std::string, MCHeard> heard;
        const auto now = std::chrono::steady_clock::now();
        std::optional<float> slowest;
        std::error_code error;

        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(StepFolder, error))
        {
            const std::string name = MCFileSystem::ToUtf8(entry.path().filename());

            if (name == StepName || entry.path().extension() == ".part")
            {
                continue;
            }

            std::string text;
            std::getline(std::ifstream(entry.path()), text);
            char* end = nullptr;
            const float time = std::strtof(text.c_str(), &end);

            // A file being replaced reads as nothing this frame.
            if (text.empty() || end != text.c_str() + text.size())
            {
                continue;
            }

            MCHeard& last = heard[name];

            if (time != last.Time)
            {
                last = {.Time = time, .Moved = now};
            }

            if (time != OutOfMission && now - last.Moved < StepStalled)
            {
                slowest = std::min(slowest.value_or(time), time);
            }
        }

        return slowest;
    }

    /// <summary>
    /// In a mission, on a game kept in step (<see cref="KeepInStep"/>): runs single player's frame, undrawn, once no other
    /// game in its mission is more than <see cref="StepAhead"/> behind, and says its time; false, running nothing,
    /// elsewhere.
    /// </summary>
    inline bool StepFrame()
    {
        // Over the results the mission's time stands, and a game stepping on it would run its clock minutes ahead of
        // one still catching up with the end, giving up on its answers: paced by the wall's clock there.
        if (StepFolder.empty() || StepTime() == OutOfMission || ScenarioResult != 0)
        {
            return false;
        }

        const auto most = std::chrono::steady_clock::now() + StepStalled;

        for (std::optional<float> slowest = SlowestStepTime();
             slowest.has_value() && *slowest < ScenarioTime - StepAhead && std::chrono::steady_clock::now() < most;
             slowest = SlowestStepTime())
        {
            std::this_thread::sleep_for(StepPoll);
        }

        // Nothing drawn unless asked (DrawSteps): no one looks at these games, and drawing was nine-tenths of their
        // frames' time.
        {
            std::optional<MCDrawingNothing> undrawn;

            if (!DrawSteps)
            {
                undrawn.emplace();
            }

            MCTestGame::RunFrame(StepFrameSeconds);
        }

        SayStepTime(StepTime());
        return true;
    }

    /// <summary>
    /// Runs a frame as long as the clock's time since the last (at <see cref="MatchSpeed"/>), so that both games' matches
    /// go on together: the tests' frames are a fixed length, however fast each game runs them. In a mission, a game kept
    /// in step runs <see cref="StepFrame"/>'s instead.
    /// </summary>
    inline void PacedFrame()
    {
        static std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();

        if (StepFrame())
        {
            last = std::chrono::steady_clock::now();
            return;
        }

        if (!ProbeReports)
        {
            std::this_thread::sleep_until(last + LeastFrame);
        }

        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::chrono::duration<float>(now - last).count() * MatchSpeed;

        if (ProbeReports && StepTime() != OutOfMission && ScenarioResult == 0)
        {
            ProbeFrames.push_back(std::chrono::duration<double, std::milli>(now - last).count());
        }

        last = now;
        MCTestGame::RunFrame(std::min(seconds, MCScenario::MaxFrameLength));

        if (ProbeReports)
        {
            GuiSystem().ReportFrame();
        }

        if (!StepFolder.empty())
        {
            SayStepTime(StepTime());
        }
    }

    /// <summary>
    /// Plays <paramref name="frame"/>s until <paramref name="done"/>, for <see cref="PeerWait"/> at most, and no longer
    /// than the host's test: whether it did.
    /// </summary>
    inline bool PlayUntil(const std::function<bool()>& done, const std::function<void()>& frame = PacedFrame)
    {
        const auto deadline = std::chrono::steady_clock::now() + PeerWait;

        while (!done())
        {
            if (std::chrono::steady_clock::now() >= deadline ||
                (!HostEnded.empty() && std::filesystem::exists(HostEnded)))
            {
                return false;
            }

            frame();
        }

        return true;
    }

    /// <summary>
    /// Plays <paramref name="frame"/>s until <paramref name="done"/>, ending the test when that doesn't come, saying
    /// <paramref name="what"/> was waited for and what the game's dialog says.
    /// </summary>
    inline void PlayTo(std::string_view what, const std::function<bool()>& done,
                       const std::function<void()>& frame = PacedFrame)
    {
        if (!PlayUntil(done, frame))
        {
            FAIL(std::format("waited for {}; the dialog says \"{}\"", what, MCTestGuest::DialogText()));
        }
    }

    /// <summary>Writes <paramref name="text"/> as the file <paramref name="path"/>, whole once it's there.</summary>
    inline void Say(const std::filesystem::path& path, std::string_view text)
    {
        std::filesystem::path unfinished = path;
        unfinished += ".part";
        std::ofstream(unfinished) << text;
        std::filesystem::rename(unfinished, path);
    }
}
