#pragma once

// Port-only (Redux HD; the workspace's SPEC-mods.md, "Loading with other mods"): what's asked about mods outside MODS:
// which ones a save plays with, whether to keep them after the game closed loading them, and what was taken out of a save.

#include "logistics/MCMods.h"
#include "logistics/MCSaves.h"
#include "ui/MCRmlFlow.h"

#include <functional>
#include <memory>

namespace MCModsAsk
{
    /// <summary>
    /// The load of the campaign's save <paramref name="save"/> made ready: <paramref name="then"/> is given it once it's known
    /// which mods it plays with, the player asked when the ones on aren't those it was last played with. CONTINUE
    /// (<paramref name="continues"/>) goes on with its own, unless the list was changed since it was saved. Never run when the
    /// player goes back. The question is asked over <paramref name="on"/>: the battle, for a load over one.
    /// </summary>
    void BeforeLoad(const MCSaves::MCSave& save, bool continues,
                    std::function<void(const std::shared_ptr<MCModsOpening>&)> then,
                    MCRmlFlow::MCOn on = MCRmlFlow::MCOn::Menus);

    /// <summary>The main menu's question once the game closed the last time while it loaded with mods on; else nothing.</summary>
    void AfterClosing();

    /// <summary>What the load <paramref name="opening"/> took out of the save, and paid for, said over its screen.</summary>
    void SayTakenOut(const std::shared_ptr<MCModsOpening>& opening);
}
