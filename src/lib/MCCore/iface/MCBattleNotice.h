#pragma once

#include "iface/MCBattlePlate.h"

#include <deque>

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-mission-save.md): a word to the player in a single-player battle (QUICK
/// SAVE's "Saved."), for a moment, on a plate at the top of the battlefield (<c>ui/battle_notice.rml</c>); and the
/// mission's own lines (SPEC-mission-events.md), one after the other, each as long as it takes to read.
/// </summary>
class MCBattleNotice final : public MCBattlePlate
{
public:
    /// <summary>How long a notice shows, in seconds.</summary>
    static constexpr double ShowsFor = 2.0;
    /// <summary>How much longer a mission's line shows for each of its letters.</summary>
    static constexpr double SecondsPerLetter = 0.05;
    /// <summary>The most of a mission's lines that wait their turn: past them the oldest goes unsaid.</summary>
    static constexpr size_t LinesWaiting = 3;

    MCBattleNotice();

    /// <summary>Under a single-player mission's loading bar (MCMission::StartInterface): the notice made, hidden.</summary>
    static void ReadAhead();

    /// <summary>Shows <paramref name="words"/>, in place of any that show.</summary>
    static void Say(std::string_view words);

    /// <summary>Shows <paramref name="line"/>, the mission's, once those before it have shown.</summary>
    static void Tell(std::string line);

    /// <summary>The mission ends, or is left: the notice closed.</summary>
    static void MissionEnding();

    /// <summary>The mission's notice, while it has one (tests).</summary>
    static std::shared_ptr<MCBattleNotice> Made();

protected:
    void OnFrame() override;

private:
    void Show(std::string_view words, double seconds);
    void ShowLine(const std::string& line);

    /// <summary>RmlUi's clock as the words went up, and how long they stay.</summary>
    double _ShownAt = 0.0;
    double _Seconds = ShowsFor;
    std::deque<std::string> _Lines;
};
