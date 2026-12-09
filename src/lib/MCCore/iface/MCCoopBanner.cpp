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
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/StringUtilities.h>

namespace
{
    constexpr const char* BannerDocument = "coop_banner.rml";

    /// <summary>The document's places (ui/coop_banner.rml), and the plate's class while it shows.</summary>
    const std::string PlateId = "plate";
    const std::string WhoId = "who";
    constexpr const char* ShownClass = "shown";
    /// <summary>The name's own class, before its colour's.</summary>
    constexpr std::string_view WhoClass = "who";

    /// <summary>The mission's banner (the battle's layer owns it).</summary>
    MCGuiHandle<MCCoopBanner> TheBanner;
}

MCCoopBanner::MCCoopBanner()
{
    SetDocument(BannerDocument);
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

    // The game goes on without it (a guest's pause is the battle's still): said, not stopped.
    if (const std::expected<void, std::string> opened = banner->Open(); !opened.has_value())
    {
        SDL_Log("Menus: the co-op banner can't open: %s", opened.error().c_str());
        banner->Close();
        TheBanner.reset();
        return;
    }

    banner->MakeLetters();
}

void MCCoopBanner::Follow()
{
    const std::shared_ptr<MCCoopBanner> banner = TheBanner.Lock();

    if (banner == nullptr || !BattleOpen())
    {
        return;
    }

    const std::optional<MCPausedBy>& pausedBy = TacticalInterface()->Battle().PausedBy;
    const MCOptionalRef<Rml::Element> plate = banner->ElementById(PlateId);
    const MCOptionalRef<Rml::Element> who = banner->ElementById(WhoId);

    if (!plate.has_value() || !who.has_value())
    {
        SDL_Log("Menus: the co-op banner has no %s or %s", PlateId.c_str(), WhoId.c_str());
        return;
    }

    if (pausedBy.has_value())
    {
        who->get().SetInnerRML(Rml::StringUtilities::EncodeRml(pausedBy->Name));
        who->get().SetClassNames(std::format("{} {}", WhoClass, MCChatView::ColourOf(pausedBy->PlayerNumber)));
    }

    plate->get().SetClass(ShownClass, pausedBy.has_value());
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

bool MCCoopBanner::PlateShown() const
{
    const MCOptionalRef<Rml::Element> plate = ElementById(PlateId);
    return Shown() && plate.has_value() && plate->get().IsClassSet(ShownClass);
}

std::string MCCoopBanner::Words() const
{
    const MCOptionalRef<Rml::Element> plate = ElementById(PlateId);

    if (!plate.has_value())
    {
        return {};
    }

    // Its text as read, in order: the name's span and the words after it.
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

void MCCoopBanner::OnLoaded(Rml::ElementDocument& /*document*/)
{
    Follow();
}
