#include "stdafx.h"
#include "iface/MCBattleNotice.h"
#include "network/MCMultiPlayer.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/StringUtilities.h>
#include <RmlUi/Core/SystemInterface.h>

namespace
{
    constexpr const char* NoticeDocument = "battle_notice.rml";
    const std::string WordsId = "words";

    /// <summary>The mission's notice (the battle's layer owns it).</summary>
    MCGuiHandle<MCBattleNotice> TheNotice;

    double RmlNow()
    {
        Rml::SystemInterface* const system = Rml::GetSystemInterface();
        return system != nullptr ? system->GetElapsedTime() : 0.0;
    }
}

MCBattleNotice::MCBattleNotice() : MCBattlePlate(NoticeDocument)
{
}

void MCBattleNotice::ReadAhead()
{
    // One left from a mission before (one that ended without MissionEnding: a test's) goes first.
    MissionEnding();
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

    if (!menus.has_value() || MultiPlayer() != nullptr)
    {
        return;
    }

    TheNotice = menus->get().Deck().CreateChild<MCBattleNotice>([](MCBattleNotice&) {});

    if (const std::shared_ptr<MCBattleNotice> notice = Made(); notice == nullptr || !notice->OpenHidden())
    {
        TheNotice.reset();
    }
}

void MCBattleNotice::Say(std::string_view words)
{
    if (const std::shared_ptr<MCBattleNotice> notice = Made(); notice != nullptr)
    {
        notice->Show(words);
    }
    else
    {
        SDL_Log("Menus: no notice to say \"%.*s\" on", static_cast<int>(words.size()), words.data());
    }
}

void MCBattleNotice::Show(std::string_view words)
{
    if (const MCOptionalRef<Rml::Element> place = ElementById(WordsId); place.has_value())
    {
        place->get().SetInnerRML(Rml::StringUtilities::EncodeRml(std::string(words)));
    }

    _ShownAt = RmlNow();
    ShowPlate(true);
}

void MCBattleNotice::OnFrame()
{
    if (PlateShown() && RmlNow() - _ShownAt >= ShowsFor)
    {
        ShowPlate(false);
    }
}

void MCBattleNotice::MissionEnding()
{
    if (const std::shared_ptr<MCBattleNotice> notice = Made(); notice != nullptr)
    {
        notice->Close();
    }

    TheNotice.reset();
}

std::shared_ptr<MCBattleNotice> MCBattleNotice::Made()
{
    return TheNotice.Lock();
}
