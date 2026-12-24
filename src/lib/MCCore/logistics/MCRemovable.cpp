#include "stdafx.h"
#include "logistics/MCRemovable.h"
#include "network/MCRemove.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Event.h>

namespace
{
    constexpr const char* PlayerAttribute = "data-remove";
    /// <summary>RmlUi's mouse buttons' numbers: the right one's.</summary>
    constexpr int RightButton = 1;
    /// <summary>The question names the player and how long they're kept out (every side's time).</summary>
    constexpr std::string_view QuestionFormat = "Remove {} from the game? They can't come back for {} minutes.";
    static_assert(MCRemove::KeptOutFor > std::chrono::minutes(1), "REMOVE's question says the minutes in the plural");
}

MCOptionalRef<Rml::Element> MCRemovable::Around(MCOptionalRef<Rml::Element> element)
{
    // RmlUi's Closest looks from the element's parent up.
    const bool found = !element.has_value() || element->get().IsClassSet(Class);
    return found ? element : MCOptionalOf(element->get().Closest(std::string(".") + Class));
}

MCOptionalRef<Rml::Element> MCRemovable::RightPressed(Rml::Event& event)
{
    const bool right = event.GetId() == Rml::EventId::Mousedown && event.GetParameter<int>("button", 0) == RightButton;
    return right ? Around(MCOptionalOf(event.GetTargetElement())) : std::nullopt;
}

uint32_t MCRemovable::PlayerOf(MCOptionalRef<const Rml::Element> removable)
{
    // (A model's numbers are ints: an id past their most reads back whole.)
    return removable.has_value() ? static_cast<uint32_t>(removable->get().GetAttribute<int>(PlayerAttribute, 0)) : 0;
}

std::string MCRemovable::Question(std::string_view name)
{
    return std::format(QuestionFormat, name, MCRemove::KeptOutFor.count());
}
