#pragma once

// Port-only (Redux HD; SPEC-mco-hosting.md's "REMOVE"): the host's REMOVE as the screens naming the players show it (the
// room's cards, logistics/MCRoomScreen; the planning's bar, logistics/MCCampaignMenu): which of a document's elements is
// another player the host can remove, and the question asked before network/MCRemove does it.

#include "lib/MCOptionalRef.h"

#include <RmlUi/Core/Types.h>

namespace MCRemovable
{
    /// <summary>The class of an element that is a player the host can remove.</summary>
    inline constexpr const char* Class = "removable";
    /// <summary>The question's answer, and what the hints call it.</summary>
    inline constexpr std::string_view Word = "Remove";
    /// <summary>CLASSIC: what a right-click on such a player does, on the ticker.</summary>
    inline constexpr std::string_view TickerHelp = "RIGHT-CLICK: REMOVE";

    /// <summary>The removable element <paramref name="element"/> is, or is in; none outside one.</summary>
    MCOptionalRef<Rml::Element> Around(MCOptionalRef<Rml::Element> element);
    /// <summary>The removable element a press (<paramref name="event"/>) of the right button is on; none otherwise.</summary>
    MCOptionalRef<Rml::Element> RightPressed(Rml::Event& event);
    /// <summary>The player <paramref name="removable"/> names (its data-remove); 0 with none.</summary>
    uint32_t PlayerOf(MCOptionalRef<const Rml::Element> removable);
    /// <summary>"Remove Ann from the game? They can't come back for 10 minutes." (MCRemove::KeptOutFor)</summary>
    std::string Question(std::string_view name);
}
