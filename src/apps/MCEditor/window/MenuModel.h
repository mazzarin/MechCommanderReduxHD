#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// Port-only (Redux HD): the editor's menus and shortcuts as Windows' resource script has them (MCEditor.rc, by
// src/mac/editor_resources.cmake), for the windows of the other systems: the Mac's menu bar, the popup menus. No Windows
// or MFC type here, as the Mac's own headers can't meet the stand-ins for them.

/// <summary>A command's key: what is pressed, and what is held with it.</summary>
struct MenuShortcut
{
    /// <summary>The character typed, or an SDL key code for one without.</summary>
    uint32_t key = 0;
    /// <summary>Whether <see cref="key"/> is what is typed, whatever is held to type it, as "+" is.</summary>
    bool isCharacter = false;
    /// <summary>The system's own for shortcuts: Command on the Mac, Control elsewhere.</summary>
    bool withCommand = false;
    bool withShift = false;
    bool withAlt = false;
    uint32_t command = 0;
};

/// <summary>A line of a menu: a command, a menu in it or a line between two groups.</summary>
struct MenuEntry
{
    enum class Kind
    {
        Item,
        Submenu,
        Separator,
    };

    Kind kind = Kind::Item;
    uint32_t command = 0;
    /// <summary>Its text, without the mark of its letter or its shortcut.</summary>
    std::string text;
    std::vector<MenuEntry> entries;
};

/// <summary>What an item shows now.</summary>
struct MenuItemState
{
    bool isEnabled = true;
    bool isChecked = false;
    /// <summary>Its own text, as "Undo Placement"; empty for the menu's.</summary>
    std::string text;
};

using CommandTest = std::function<bool(uint32_t command)>;

/// <summary>
/// The menu bar's menus, with the Mission menu of a match's map or a solo mission's, of the commands
/// <paramref name="has"/> says there are: a menu left empty goes, and the lines around nothing.
/// </summary>
std::vector<MenuEntry> menuBarOf(bool forMatch, const CommandTest& has);
/// <summary>The text of <paramref name="command"/> in <paramref name="menus"/>; empty for one they haven't.</summary>
std::string menuTextOf(const std::vector<MenuEntry>& menus, uint32_t command);
/// <summary>
/// Adds the maps last opened to the File menu of <paramref name="menus"/>, under Open: a menu of their
/// <paramref name="names"/>, whose commands go on from ID_FILE_MRU_FIRST. Without any there is none.
/// </summary>
/// <remarks>Windows' editor keeps the list, and its menu has no place for it.</remarks>
void addRecentMaps(std::vector<MenuEntry>& menus, const std::vector<std::string>& names);
/// <summary>The popup menu <paramref name="id"/>, of those commands.</summary>
std::vector<MenuEntry> popupMenuOf(uint32_t id, const CommandTest& has);
/// <summary>The shortcuts, in the script's order.</summary>
const std::vector<MenuShortcut>& menuShortcuts();
/// <summary>The one shown beside a command: the first with the Command key, else the first; none without any.</summary>
std::optional<MenuShortcut> shortcutOf(uint32_t command);
/// <summary>How a shortcut is written: "Cmd+Shift+V" on the Mac, "Ctrl+Shift+V" elsewhere, "Up Arrow".</summary>
std::string shortcutText(const MenuShortcut& shortcut);
/// <summary>
/// The command of a key pressed, given the key's code, the character it types and what is held; none for one without.
/// </summary>
std::optional<uint32_t> commandOfKey(uint32_t key, uint32_t character, bool withCommand, bool withShift, bool withAlt);
