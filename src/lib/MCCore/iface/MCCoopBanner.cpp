#include "stdafx.h"
#include "iface/MCCoopBanner.h"
#include "iface/MCBattleModel.h"
#include "iface/MCTacticalInterface.h"
#include "logistics/MCChatView.h"
#include "mission/MCCoopIds.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlMenus.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>

namespace
{
    constexpr const char* BannerDocument = "coop_banner.rml";

    /// <summary>The document's place for the host's name (ui/coop_banner.rml).</summary>
    const std::string WhoId = "who";
    /// <summary>The name's own class, before its colour's.</summary>
    constexpr std::string_view WhoClass = "who";

    /// <summary>The mission's banner (the battle's layer owns it).</summary>
    MCGuiHandle<MCCoopBanner> TheBanner;
}

MCCoopBanner::MCCoopBanner() : MCBattlePlate(BannerDocument)
{
}

void MCCoopBanner::ReadAhead()
{
    // One left from a mission before (one that ended without MissionEnding: a test's) goes first.
    MissionEnding();
    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

    if (!menus.has_value() || !MCCoopIds::InForce())
    {
        return;
    }

    TheBanner = menus->get().Deck().CreateChild<MCCoopBanner>([](MCCoopBanner&) {});
    const std::shared_ptr<MCCoopBanner> banner = TheBanner.Lock();

    if (banner == nullptr)
    {
        SDL_Log("Menus: the co-op banner %s couldn't be made", BannerDocument);
        return;
    }

    // The game goes on without it: a guest's pause is the battle's still.
    if (!banner->OpenHidden())
    {
        TheBanner.reset();
    }
}

void MCCoopBanner::Follow()
{
    const std::shared_ptr<MCCoopBanner> banner = TheBanner.Lock();

    if (banner == nullptr || !BattleOpen())
    {
        return;
    }

    const std::optional<MCPausedBy>& pausedBy = TacticalInterface()->Battle().PausedBy;
    const MCOptionalRef<Rml::Element> who = banner->ElementById(WhoId);

    if (!who.has_value())
    {
        SDL_Log("Menus: the co-op banner has no %s", WhoId.c_str());
        return;
    }

    if (pausedBy.has_value())
    {
        who->get().SetInnerRML(Rml::StringUtilities::EncodeRml(pausedBy->Name));
        who->get().SetClassNames(std::format("{} {}", WhoClass, MCChatView::ColourOf(pausedBy->PlayerNumber)));
    }

    banner->ShowPlate(pausedBy.has_value());
}

void MCCoopBanner::MissionEnding()
{
    if (const std::shared_ptr<MCCoopBanner> banner = TheBanner.Lock(); banner != nullptr)
    {
        banner->Close();
    }

    TheBanner.reset();
}

std::shared_ptr<MCCoopBanner> MCCoopBanner::Made()
{
    return TheBanner.Lock();
}

void MCCoopBanner::OnLoaded(Rml::ElementDocument& /*document*/)
{
    Follow();
}
