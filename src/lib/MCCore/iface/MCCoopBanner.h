#pragma once

#include "lib/MCOptionalRef.h"
#include "ui/MCRmlScreen.h"

#include <memory>

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-coop.md, "Pause, ending early and marks"): on a co-op guest's game, while
/// the host has paused the mission for everyone, a banner at the top of the battlefield naming the host in their chat
/// colour (<c>ui/coop_banner.rml</c>), in both styles. It lives on the battle's own layer (MCRmlMenus::Deck), made under
/// a co-op mission's loading bar and open from then on, its plate shown while the battle model names who paused
/// (MCBattleModel::PausedBy); it takes no events.
/// </summary>
class MCCoopBanner final : public MCRmlScreen
{
public:
    MCCoopBanner();

    /// <summary>
    /// Under a co-op mission's loading bar (MCMission::StartInterface): the banner made and opened on the battle's layer,
    /// its plate hidden, so its first show reads and lays out nothing. Nothing outside co-op.
    /// </summary>
    static void ReadAhead();
    /// <summary>The plate shown, naming the host, while the battle model names who paused; hidden otherwise.</summary>
    static void Follow();
    /// <summary>The mission ends: the banner closed.</summary>
    static void MissionEnding();
    /// <summary>The mission's banner, while it has one (tests).</summary>
    static std::shared_ptr<MCCoopBanner> Made();

    /// <summary>Whether its plate shows.</summary>
    bool PlateShown() const;
    /// <summary>The plate's words as they show (tests).</summary>
    std::string Words() const;

protected:
    void OnLoaded(Rml::ElementDocument& document) override;
};
