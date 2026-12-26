#include "stdafx.h"
#include "window/MenuModel.h"
#include "resource.h"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_keycode.h>

#include <string_view>
#include <utility>

namespace
{
    enum class MenuLineKind
    {
        Menu,
        Popup,
        Item,
        Separator,
        End,
    };

    /// <summary>A line of a menu in the resource script.</summary>
    struct MenuLine
    {
        MenuLineKind kind;
        uint32_t id;
        const char* text;
    };

    /// <summary>A line of its table of shortcuts: the key ("A", "VK_DELETE"), the command, and what is held.</summary>
    struct ShortcutLine
    {
        const char* key;
        uint32_t id;
        const char* options;
    };

#include "EditorMenus.inc"

    /// <summary>The keys the script names, and how a menu writes them.</summary>
    struct NamedKey
    {
        std::string_view name;
        uint32_t key;
        std::string_view text;
    };

    constexpr NamedKey NAMED_KEYS[] = {
        {"VK_ADD", SDLK_KP_PLUS, "+"},
        {"VK_SUBTRACT", SDLK_KP_MINUS, "-"},
        {"VK_BACK", SDLK_BACKSPACE, "Backspace"},
        {"VK_DELETE", SDLK_DELETE, "Delete"},
        {"VK_INSERT", SDLK_INSERT, "Insert"},
        {"VK_ESCAPE", SDLK_ESCAPE, "Esc"},
        {"VK_RETURN", SDLK_RETURN, "Enter"},
        {"VK_SPACE", SDLK_SPACE, "Spacebar"},
        {"VK_UP", SDLK_UP, "Up Arrow"},
        {"VK_DOWN", SDLK_DOWN, "Down Arrow"},
        {"VK_LEFT", SDLK_LEFT, "Left Arrow"},
        {"VK_RIGHT", SDLK_RIGHT, "Right Arrow"},
        {"VK_F1", SDLK_F1, "F1"},
        {"VK_F6", SDLK_F6, "F6"},
        {"VK_F10", SDLK_F10, "F10"},
    };

    /// <summary>How the system's own key for shortcuts is written.</summary>
#ifdef __APPLE__
    constexpr std::string_view COMMAND_KEY = "Cmd+";
#else
    constexpr std::string_view COMMAND_KEY = "Ctrl+";
#endif

    /// <summary>The File menu's text, and that of the maps last opened, as the Mac's programs have it.</summary>
    constexpr std::string_view FILE_MENU = "File";
    constexpr char RECENT_MENU[] = "Open Recent";

    /// <summary>The Mission menu's text, whose items are the map's own menu's.</summary>
    constexpr std::string_view MISSION_MENU = "Mission";

    /// <summary>An item's text without its letter's mark, and without its shortcut, which comes from the table.</summary>
    std::string plainText(std::string_view text)
    {
        std::string plain(text.substr(0, text.find('\t')));
        std::erase(plain, '&');
        return plain;
    }

    /// <summary>The entries from line <paramref name="at"/> to their end, which it's left after.</summary>
    std::vector<MenuEntry> readEntries(size_t& at)
    {
        std::vector<MenuEntry> entries;

        while (at < std::size(MENU_LINES))
        {
            const MenuLine& line = MENU_LINES[at++];

            switch (line.kind)
            {
                case MenuLineKind::Popup:
                {
                    MenuEntry entry{.kind = MenuEntry::Kind::Submenu, .text = plainText(line.text)};
                    entry.entries = readEntries(at);
                    entries.push_back(std::move(entry));
                    break;
                }

                case MenuLineKind::Item:
                    entries.push_back({.command = line.id, .text = plainText(line.text)});
                    break;
                case MenuLineKind::Separator:
                    entries.push_back({.kind = MenuEntry::Kind::Separator});
                    break;
                default:
                    return entries;
            }
        }

        return entries;
    }

    /// <summary>Menu <paramref name="id"/> of the script; empty when it has none.</summary>
    std::vector<MenuEntry> readMenu(uint32_t id)
    {
        for (size_t i = 0; i < std::size(MENU_LINES); i++)
        {
            if (MENU_LINES[i].kind == MenuLineKind::Menu && MENU_LINES[i].id == id)
            {
                i++;
                return readEntries(i);
            }
        }

        return {};
    }

    /// <summary>Leaves only what can be chosen, and a line only between two groups.</summary>
    void keepOnly(std::vector<MenuEntry>& entries, const CommandTest& has)
    {
        std::vector<MenuEntry> kept;
        bool isLineDue = false;

        for (MenuEntry& entry : entries)
        {
            if (entry.kind == MenuEntry::Kind::Separator)
            {
                isLineDue = !kept.empty();
                continue;
            }

            keepOnly(entry.entries, has);

            if (entry.kind == MenuEntry::Kind::Submenu ? entry.entries.empty() : !has(entry.command))
            {
                continue;
            }

            if (std::exchange(isLineDue, false))
            {
                kept.push_back({.kind = MenuEntry::Kind::Separator});
            }

            kept.push_back(std::move(entry));
        }

        entries = std::move(kept);
    }

    MenuShortcut readShortcut(const ShortcutLine& line)
    {
        const std::string_view options = line.options;
        const std::string_view key = line.key;
        MenuShortcut shortcut{.isCharacter = options.starts_with("ASCII"),
                              .withCommand = options.contains("CONTROL"),
                              .withShift = options.contains("SHIFT"),
                              .withAlt = options.contains("ALT"),
                              .command = line.id};
        const auto named = std::ranges::find(NAMED_KEYS, key, &NamedKey::name);

        if (named != std::end(NAMED_KEYS))
        {
            shortcut.key = named->key;
        }
        else
        {
            // SDL's code of a letter's key is its small one.
            const char character = key.front();
            shortcut.key = static_cast<uint8_t>(
                !shortcut.isCharacter && character >= 'A' && character <= 'Z' ? character - 'A' + 'a' : character);
        }

        return shortcut;
    }
}

std::vector<MenuEntry> menuBarOf(bool forMatch, const CommandTest& has)
{
    std::vector<MenuEntry> menus = readMenu(IDR_MAINFRAME);

    if (const auto mission = std::ranges::find(menus, MISSION_MENU, &MenuEntry::text); mission != menus.end())
    {
        mission->entries = readMenu(forMatch ? IDR_MULTIPLAYER_MISSION_MENU : IDR_SOLO_MISSION_MENU);
    }

    keepOnly(menus, has);
    return menus;
}

std::string menuTextOf(const std::vector<MenuEntry>& menus, uint32_t command)
{
    for (const MenuEntry& entry : menus)
    {
        if (entry.kind == MenuEntry::Kind::Item && entry.command == command)
        {
            return entry.text;
        }

        if (std::string text = menuTextOf(entry.entries, command); !text.empty())
        {
            return text;
        }
    }

    return {};
}

void addRecentMaps(std::vector<MenuEntry>& menus, const std::vector<std::string>& names)
{
    const auto file = std::ranges::find(menus, FILE_MENU, &MenuEntry::text);

    if (names.empty() || file == menus.end())
    {
        return;
    }

    MenuEntry recent{.kind = MenuEntry::Kind::Submenu, .text = RECENT_MENU};

    for (const std::string& name : names)
    {
        recent.entries.push_back(
            {.command = ID_FILE_MRU_FIRST + static_cast<uint32_t>(recent.entries.size()), .text = name});
    }

    const auto open = std::ranges::find(file->entries, uint32_t{ID_FILE_OPEN}, &MenuEntry::command);
    file->entries.insert(open != file->entries.end() ? open + 1 : open, std::move(recent));
}

std::vector<MenuEntry> popupMenuOf(uint32_t id, const CommandTest& has)
{
    std::vector<MenuEntry> menus = readMenu(id);

    // The script has a popup menu in a menu of its own.
    std::vector<MenuEntry> entries = menus.empty() ? std::vector<MenuEntry>() : std::move(menus.front().entries);
    keepOnly(entries, has);
    return entries;
}

const std::vector<MenuShortcut>& menuShortcuts()
{
    static const std::vector<MenuShortcut> shortcuts = []
    {
        std::vector<MenuShortcut> read;
        std::ranges::transform(SHORTCUT_LINES, std::back_inserter(read), readShortcut);
        return read;
    }();
    return shortcuts;
}

std::optional<MenuShortcut> shortcutOf(uint32_t command)
{
    std::optional<MenuShortcut> best;

    for (const MenuShortcut& shortcut : menuShortcuts())
    {
        if (shortcut.command == command && (!best.has_value() || (shortcut.withCommand && !best->withCommand)))
        {
            best = shortcut;
        }
    }

    return best;
}

std::string shortcutText(const MenuShortcut& shortcut)
{
    std::string text;
    text += shortcut.withCommand ? COMMAND_KEY : "";
    text += shortcut.withShift ? "Shift+" : "";
    text += shortcut.withAlt ? "Alt+" : "";
    const auto named = std::ranges::find(NAMED_KEYS, shortcut.key, &NamedKey::key);

    if (named != std::end(NAMED_KEYS))
    {
        text += named->text;
    }
    else
    {
        text += static_cast<char>(shortcut.key >= 'a' && shortcut.key <= 'z' ? shortcut.key - 'a' + 'A' : shortcut.key);
    }

    return text;
}

std::optional<uint32_t> commandOfKey(uint32_t key, uint32_t character, bool withCommand, bool withShift, bool withAlt)
{
    for (const MenuShortcut& shortcut : menuShortcuts())
    {
        const bool isIt = shortcut.isCharacter ? shortcut.key == character && !withCommand && !withAlt
                                               : shortcut.key == key && shortcut.withCommand == withCommand &&
                                                     shortcut.withShift == withShift && shortcut.withAlt == withAlt;

        if (isIt)
        {
            return shortcut.command;
        }
    }

    return std::nullopt;
}
