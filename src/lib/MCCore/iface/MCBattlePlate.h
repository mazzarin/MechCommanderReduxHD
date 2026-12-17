#pragma once

#include "ui/MCRmlScreen.h"

#include <memory>

/// <summary>
/// Port-only (Redux HD): a plate of words at the top of the battlefield, in both styles (a co-op guest's "paused the
/// mission", QUICK SAVE's "Saved."): a document with one place, <c>plate</c>, on the battle's own layer
/// (MCRmlMenus::Deck), made under the mission's loading bar and open from then on with its plate hidden, so its first
/// show reads and lays out nothing. It takes no events.
/// </summary>
class MCBattlePlate : public MCRmlScreen
{
public:
    /// <summary>Whether its plate shows.</summary>
    bool PlateShown() const;

    /// <summary>The plate's words as they show (tests).</summary>
    std::string Words() const;

    bool OnlyWords() const override { return true; }

protected:
    explicit MCBattlePlate(const char* document);

    /// <summary>The plate shown, or hidden.</summary>
    void ShowPlate(bool shown);

    /// <summary>
    /// Opened on the battle's layer, its letters made; false, the log told and it closed, when it can't open (the battle
    /// goes on without it).
    /// </summary>
    bool OpenHidden();
};
