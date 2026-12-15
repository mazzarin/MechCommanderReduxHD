#include "stdafx.h"
#include "iface/MCBattlePlate.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>

namespace
{
    /// <summary>The documents' place (ui/coop_banner.rml, ui/battle_notice.rml), and its class while it shows.</summary>
    const std::string PlateId = "plate";
    constexpr const char* ShownClass = "shown";
}

MCBattlePlate::MCBattlePlate(const char* document)
{
    SetDocument(document);
}

bool MCBattlePlate::OpenHidden()
{
    // The game goes on without it: said, not stopped.
    if (const std::expected<void, std::string> opened = Open(); !opened.has_value())
    {
        SDL_Log("Menus: a plate over the battlefield can't open: %s", opened.error().c_str());
        Close();
        return false;
    }

    MakeLetters();
    return true;
}

void MCBattlePlate::ShowPlate(bool shown)
{
    if (const MCOptionalRef<Rml::Element> plate = ElementById(PlateId); plate.has_value())
    {
        plate->get().SetClass(ShownClass, shown);
    }
    else
    {
        SDL_Log("Menus: a plate over the battlefield has no %s", PlateId.c_str());
    }
}

bool MCBattlePlate::PlateShown() const
{
    const MCOptionalRef<Rml::Element> plate = ElementById(PlateId);
    return Shown() && plate.has_value() && plate->get().IsClassSet(ShownClass);
}

std::string MCBattlePlate::Words() const
{
    const MCOptionalRef<Rml::Element> plate = ElementById(PlateId);

    if (!plate.has_value())
    {
        return {};
    }

    // Its text as read, in order.
    std::string words;
    const std::function<void(Rml::Element&)> read = [&words, &read](Rml::Element& element)
    {
        if (const auto* const text = dynamic_cast<const Rml::ElementText*>(&element); text != nullptr)
        {
            words += text->GetText();
        }

        for (int child = 0; child < element.GetNumChildren(); ++child)
        {
            read(*element.GetChild(child));
        }
    };

    read(plate->get());
    return words;
}
