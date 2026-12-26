#pragma once

#include "window/MenuModel.h"

#include <functional>
#include <memory>

// Port-only (Redux HD): the system's own menu bar, where it has one (the Mac's, MenuBarMac.mm).

class MenuBar
{
public:
    /// <summary>What a command's item shows, asked as its menu opens.</summary>
    using State = std::function<MenuItemState(uint32_t command)>;
    /// <summary>Takes the command chosen.</summary>
    using Chosen = std::function<void(uint32_t command)>;

    virtual ~MenuBar() = default;
    /// <summary>Shows <paramref name="menus"/> in the bar, in the place of those before.</summary>
    virtual void show(const std::vector<MenuEntry>& menus) = 0;
    /// <summary>What it shows, a line an item, for a script to check.</summary>
    virtual std::string text() const = 0;
};

#ifdef __APPLE__
/// <summary>
/// The Mac's menu bar, after SDL has started its video. <paramref name="aboutCommand"/> and <paramref name="exitCommand"/>
/// are in the menu with the program's name, where the Mac's programs have them.
/// </summary>
std::unique_ptr<MenuBar> makeMacMenuBar(MenuBar::State state, MenuBar::Chosen chosen, uint32_t aboutCommand,
                                        uint32_t exitCommand);
#endif
