#include "stdafx.h"
#include "BattleState.h"
#include "BusyBattle.h"
#include "MCTest.h"
#include "TestGame.h"
#include "camera/MCCamera.h"
#include "camera/MCCameraList.h"
#include "main/MCMissionGlobals.h"
#include "mission/MCMission.h"
#include "mission/MCScenario.h"
#include "platform/MCUtf8Path.h"
#include "save/MCBattleSave.h"

// Port-only (the workspace's SPEC-mission-save.md, "Tests"): a battle saved and loaded goes on as if it had never been
// saved. The states compared are read from the live game by BattleState, never by the save's own code.

namespace
{
    using namespace MCBusyBattle;

    /// <summary>Each turn's state after a save, a hash a part.</summary>
    using MCPlayed = std::vector<MCTestGame::MCPartHashes>;

    constexpr size_t MostShownLines = 12;

    /// <summary>The lines two texts differ in, a few of them, each with the section it is in.</summary>
    void ShowDifferences(std::string_view name, const std::string& before, const std::string& after)
    {
        std::istringstream first(before);
        std::istringstream second(after);
        std::string a;
        std::string b;
        std::string section;
        size_t shown = 0;

        while (shown < MostShownLines)
        {
            const bool hasA = static_cast<bool>(std::getline(first, a));
            const bool hasB = static_cast<bool>(std::getline(second, b));

            if (!hasA && !hasB)
            {
                break;
            }

            if (hasA && a.starts_with('['))
            {
                section = a;
            }

            if (!hasA || !hasB || a != b)
            {
                std::cout << std::format("  {} {}: {} | {}\n", name, section, hasA ? a.substr(0, 160) : "(end)",
                                         hasB ? b.substr(0, 160) : "(end)");
                shown++;
            }
        }
    }

    void ShowParts(std::string_view when, const MCTestGame::MCPartHashes& wanted, const MCTestGame::MCPartHashes& got)
    {
        for (size_t part = 0; part < wanted.size(); part++)
        {
            if (wanted[part] != got[part])
            {
                std::cout << std::format("  {}: {} differ\n", when, MCTestGame::StatePartNames[part]);
            }
        }
    }

    void PlayTurn(int32_t turn)
    {
        Stage(turn);
        MCVector3D looksAt = InView(turn);
        ActiveMainCamera()->SetPosition(looksAt);
        MCTestGame::RunFrame(TurnSeconds);
    }

    std::array<std::string, MCTestGame::StatePartCount> Listings()
    {
        std::array<std::string, MCTestGame::StatePartCount> listings;

        for (size_t part = 0; part < listings.size(); part++)
        {
            listings[part] = MCTestGame::PartListing(static_cast<MCTestGame::MCStatePart>(part));
        }

        return listings;
    }

    /// <summary>
    /// The busy battle played to the end of turn <paramref name="savedTurn"/> and saved, <paramref name="after"/> turns
    /// more played, then the save loaded over the mission loaded afresh and the same turns played again.
    /// </summary>
    void SavedAndLoadedAt(int32_t savedTurn, int32_t after)
    {
        if (!MCTestGame::Available())
        {
            return;
        }

        REQUIRE(MCTestGame::StartMission(StageSegment));
        const std::string mission = Mission()->Scenarios[static_cast<size_t>(Mission()->CurrentScenario)];

        for (int32_t turn = 0; turn <= savedTurn; turn++)
        {
            PlayTurn(turn);
        }

        const std::string saved = MCBattleSave::Write();
        const MCTestGame::MCPartHashes atSave = MCTestGame::PartHashes();
        const auto listed = Listings();
        MCPlayed unbroken;

        for (int32_t turn = savedTurn + 1; turn <= savedTurn + after; turn++)
        {
            PlayTurn(turn);
            unbroken.push_back(MCTestGame::PartHashes());
        }

        const std::expected<void, std::string> restored = Mission()->RestoreBattle(mission, saved);

        if (!restored.has_value())
        {
            std::cout << "  " << restored.error() << "\n";
        }

        REQUIRE(restored.has_value());
        const std::string again = MCBattleSave::Write();
        ShowDifferences("the save", saved, again);
        CHECK(saved == again);
        const MCTestGame::MCPartHashes atLoad = MCTestGame::PartHashes();

        if (atLoad != atSave)
        {
            const auto now = Listings();

            for (size_t part = 0; part < now.size(); part++)
            {
                ShowDifferences(MCTestGame::StatePartNames[part], listed[part], now[part]);
            }
        }

        CHECK(atLoad == atSave);

        for (int32_t turn = savedTurn + 1; turn <= savedTurn + after; turn++)
        {
            PlayTurn(turn);
            const MCTestGame::MCPartHashes now = MCTestGame::PartHashes();
            const MCTestGame::MCPartHashes& wanted = unbroken[static_cast<size_t>(turn - savedTurn - 1)];

            if (now != wanted)
            {
                ShowParts(std::format("turn {}", turn), wanted, now);
                CHECK(now == wanted);
                return;
            }
        }
    }
}

TEST_CASE_ISOLATED("mission save: a busy battle saved and loaded goes on the same, jumps, fires and a strike under way")
{
    SavedAndLoadedAt(55, 300);
}
