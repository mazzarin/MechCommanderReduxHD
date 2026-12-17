#pragma once

#include "iface/MCBattlePlate.h"

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-mission-save.md): a word to the player in a single-player battle (QUICK
/// SAVE's "Saved."), for a moment, on a plate at the top of the battlefield (<c>ui/battle_notice.rml</c>).
/// </summary>
class MCBattleNotice final : public MCBattlePlate
{
public:
    /// <summary>How long a notice shows, in seconds.</summary>
    static constexpr double ShowsFor = 2.0;

    MCBattleNotice();

    /// <summary>Under a single-player mission's loading bar (MCMission::StartInterface): the notice made, hidden.</summary>
    static void ReadAhead();

    /// <summary>Shows <paramref name="words"/>, in place of any that show.</summary>
    static void Say(std::string_view words);

    /// <summary>The mission ends, or is left: the notice closed.</summary>
    static void MissionEnding();

    /// <summary>The mission's notice, while it has one (tests).</summary>
    static std::shared_ptr<MCBattleNotice> Made();

protected:
    void OnFrame() override;

private:
    void Show(std::string_view words);

    /// <summary>RmlUi's clock as the words went up.</summary>
    double _ShownAt = 0.0;
};
