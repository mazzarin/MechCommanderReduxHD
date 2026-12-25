#include "stdafx.h"
#include "ui/MCMenusStyle.h"
#include "gui/MCScreenChange.h"
#include "main/MCPrefs.h"
#include "ui/MCRmlFlow.h"
#include "ui/MCRmlLayer.h"
#include "ui/MCRmlScreen.h"

int GMenusStyle = std::to_underlying(MCInterfaceStyle::Classic);

namespace
{
    bool Pressed = false;
}

MCInterfaceStyle MCMenusStyle::Now()
{
    return GMenusStyle == std::to_underlying(MCInterfaceStyle::Modern) ? MCInterfaceStyle::Modern
                                                                       : MCInterfaceStyle::Classic;
}

bool MCMenusStyle::Classic()
{
    return Now() == MCInterfaceStyle::Classic;
}

void MCMenusStyle::Press()
{
    Pressed = true;
}

void MCMenusStyle::Tend()
{
    // (A press as one screen gives way to the next is the next one's, once it's up.)
    if (MCScreenChange::Running() || !std::exchange(Pressed, false))
    {
        return;
    }

    const MCOptionalRef<MCRmlMenus> menus = MCRmlMenus::Running();

    if (!menus.has_value())
    {
        return;
    }

    std::vector<std::shared_ptr<MCRmlScreen>> shown = menus->get().Menus().ShownTopFirst();
    // The mission's own (its results), under what stands over them.
    std::ranges::copy(menus->get().Mission().ShownTopFirst(), std::back_inserter(shown));

    if (shown.empty() || !std::ranges::all_of(shown, [](const std::shared_ptr<MCRmlScreen>& screen)
                                              { return screen->SwitchesStyle() || screen->SwitchesSoon(); }))
    {
        return;
    }

    if (!std::ranges::all_of(shown, &MCRmlScreen::SwitchesStyle))
    {
        // Done once what is waited for has come.
        Pressed = true;
        return;
    }

    const uint64_t from = SDL_GetTicksNS();
    GMenusStyle = std::to_underlying(Classic() ? MCInterfaceStyle::Modern : MCInterfaceStyle::Classic);
    // The menus' pictures follow the style too (MCRmlFlow's HdArt), read again as they're asked for.
    static_cast<void>(MCRmlFlow::Menus());

    // The one at the bottom first, so each comes up over the one it stood over.
    for (const std::shared_ptr<MCRmlScreen>& screen : std::views::reverse(shown))
    {
        screen->Restyle();

        if (!screen->Error().empty())
        {
            MCRmlFlow::Broken(std::format("the menus can't switch style: {}", screen->Error()));
        }
    }

    SavePrefs();
    SDL_Log("Menus: switched to %s in %.1f ms", Classic() ? "CLASSIC" : "MODERN",
            static_cast<double>(SDL_GetTicksNS() - from) / SDL_NS_PER_MS);
}
