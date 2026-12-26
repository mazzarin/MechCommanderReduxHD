// Built without the precompiled header, whose stand-ins for Windows' types can't meet the Mac's own headers.
#include "window/MenuBar.h"

#import <Cocoa/Cocoa.h>

#include <SDL3/SDL_keycode.h>

#include <algorithm>
#include <iterator>
#include <utility>

// Port-only (Redux HD): the editor's menus in the Mac's menu bar.

/// <summary>Takes the menus' items: says what each shows as its menu opens, and gives the one chosen on.</summary>
@interface MCEditorMenuTarget : NSObject <NSMenuItemValidation, NSMenuDelegate>
- (instancetype)initWithState:(MenuBar::State)state chosen:(MenuBar::Chosen)chosen;
- (void)choose:(NSMenuItem*)item;
@end

@implementation MCEditorMenuTarget
{
    MenuBar::State _state;
    MenuBar::Chosen _chosen;
}

- (instancetype)initWithState:(MenuBar::State)state chosen:(MenuBar::Chosen)chosen
{
    if ((self = [super init]) != nil)
    {
        _state = std::move(state);
        _chosen = std::move(chosen);
    }

    return self;
}

- (void)menuNeedsUpdate:(NSMenu*)menu
{
    // The Mac adds its commands for text (AutoFill, Writing Tools, dictation, emoji) to a menu called Edit; this one's are
    // the map's.
    for (NSMenuItem* item in [menu.itemArray copy])
    {
        const bool isOwnMenu = item.submenu != nil && item.submenu.delegate == self;

        if (!item.separatorItem && item.target != self && !isOwnMenu)
        {
            [menu removeItem:item];
        }
    }

    while (menu.numberOfItems > 0 && menu.itemArray.lastObject.separatorItem)
    {
        [menu removeItemAtIndex:menu.numberOfItems - 1];
    }
}

- (BOOL)validateMenuItem:(NSMenuItem*)item
{
    const MenuItemState state = _state(static_cast<uint32_t>(item.tag));
    item.state = state.isChecked ? NSControlStateValueOn : NSControlStateValueOff;

    if (!state.text.empty())
    {
        item.title = @(state.text.c_str());
    }

    return state.isEnabled ? YES : NO;
}

- (void)choose:(NSMenuItem*)item
{
    // A shortcut's key comes to the window too, which does it: once is enough. The menus' own, as Quit's, isn't one of the
    // window's.
    NSEvent* event = NSApp.currentEvent;
    const bool isByShortcut = event.type == NSEventTypeKeyDown && item.keyEquivalent.length > 0 &&
                              [event.charactersIgnoringModifiers caseInsensitiveCompare:item.keyEquivalent] == NSOrderedSame;

    if (const auto command = static_cast<uint32_t>(item.tag); !isByShortcut || !shortcutOf(command).has_value())
    {
        _chosen(command);
    }
}

@end

namespace
{
    /// <summary>The Mac's names of the keys that type no letter, by SDL's.</summary>
    constexpr std::pair<uint32_t, unichar> FUNCTION_KEYS[] = {
        {SDLK_UP, NSUpArrowFunctionKey},     {SDLK_DOWN, NSDownArrowFunctionKey},
        {SDLK_LEFT, NSLeftArrowFunctionKey}, {SDLK_RIGHT, NSRightArrowFunctionKey},
        {SDLK_F1, NSF1FunctionKey},          {SDLK_F6, NSF6FunctionKey},
        {SDLK_F10, NSF10FunctionKey},        {SDLK_KP_PLUS, '+'},
        {SDLK_KP_MINUS, '-'},
    };

    /// <summary>
    /// Gives <paramref name="item"/> the shortcut of its command. Only one with Command goes through the menu: the view
    /// that has the keys takes the others first, and the menu only shows them.
    /// </summary>
    void setShortcut(NSMenuItem* item, uint32_t command)
    {
        const std::optional<MenuShortcut> shortcut = shortcutOf(command);

        if (!shortcut.has_value())
        {
            return;
        }

        const auto* function =
            std::ranges::find(FUNCTION_KEYS, shortcut->key, &std::pair<uint32_t, unichar>::first);
        const unichar key =
            function != std::end(FUNCTION_KEYS) ? function->second : static_cast<unichar>(shortcut->key);
        item.keyEquivalent = [NSString stringWithCharacters:&key length:1];
        item.keyEquivalentModifierMask = (shortcut->withCommand ? NSEventModifierFlagCommand : 0) |
                                         (shortcut->withShift ? NSEventModifierFlagShift : 0) |
                                         (shortcut->withAlt ? NSEventModifierFlagOption : 0);
    }

    /// <summary>The bar's menus as text, for a script: each item under its menu, with its shortcut.</summary>
    void addText(NSMenu* menu, int depth, std::string& text)
    {
        if (menu.delegate != nil)
        {
            // As it opens.
            [menu.delegate menuNeedsUpdate:menu];
        }

        for (NSMenuItem* item in menu.itemArray)
        {
            text += std::string(static_cast<size_t>(depth) * 2, ' ');
            text += item.separatorItem ? "-" : item.title.UTF8String;

            if (item.keyEquivalent.length > 0)
            {
                const NSEventModifierFlags held = item.keyEquivalentModifierMask;
                text += "  [";
                text += (held & NSEventModifierFlagCommand) != 0 ? "Cmd+" : "";
                text += (held & NSEventModifierFlagOption) != 0 ? "Option+" : "";
                text += (held & NSEventModifierFlagShift) != 0 ? "Shift+" : "";
                const unichar key = [item.keyEquivalent characterAtIndex:0];
                const bool isPlain = key > ' ' && key < 0x7f;
                text += isPlain ? std::string(1, static_cast<char>(key)) : "key " + std::to_string(key);
                text += "]";
            }

            text += "\n";

            if (item.submenu != nil)
            {
                addText(item.submenu, depth + 1, text);
            }
        }
    }

    class MacMenuBar final : public MenuBar
    {
    public:
        MacMenuBar(State state, Chosen chosen, uint32_t aboutCommand, uint32_t exitCommand)
            : _target([[MCEditorMenuTarget alloc] initWithState:std::move(state) chosen:std::move(chosen)])
            , _aboutCommand(aboutCommand)
            , _exitCommand(exitCommand)
        {
        }

        ~MacMenuBar() override { NSApp.mainMenu = nil; }

        void show(const std::vector<MenuEntry>& menus) override
        {
            NSMenu* bar = [[NSMenu alloc] init];
            [bar addItem:programsMenu()];

            for (const MenuEntry& menu : menus)
            {
                NSMenuItem* item = itemOf(menu);

                if (item.submenu.numberOfItems > 0)
                {
                    [bar addItem:item];
                }
            }

            NSApp.mainMenu = bar;
        }

        std::string text() const override
        {
            std::string text;
            addText(NSApp.mainMenu, 0, text);
            return text;
        }

    private:
        /// <summary>The menu with the program's name: the Mac's own commands of a program, and the one to end it.</summary>
        NSMenuItem* programsMenu()
        {
            // As the Mac's own menu bar and Dock call it.
            NSString* name = NSRunningApplication.currentApplication.localizedName ?: NSProcessInfo.processInfo.processName;
            NSMenu* menu = [[NSMenu alloc] init];
            NSMenuItem* about = [menu addItemWithTitle:[@"About " stringByAppendingString:name]
                                                action:@selector(choose:)
                                         keyEquivalent:@""];
            about.target = _target;
            about.tag = _aboutCommand;
            [menu addItem:NSMenuItem.separatorItem];
            NSMenuItem* hide = [menu addItemWithTitle:[@"Hide " stringByAppendingString:name]
                                               action:@selector(hide:)
                                        keyEquivalent:@"h"];
            hide.target = NSApp;
            NSMenuItem* others = [menu addItemWithTitle:@"Hide Others"
                                                 action:@selector(hideOtherApplications:)
                                          keyEquivalent:@"h"];
            others.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
            [menu addItemWithTitle:@"Show All" action:@selector(unhideAllApplications:) keyEquivalent:@""];
            [menu addItem:NSMenuItem.separatorItem];
            NSMenuItem* quit = [menu addItemWithTitle:[@"Quit " stringByAppendingString:name]
                                               action:@selector(choose:)
                                        keyEquivalent:@"q"];
            quit.target = _target;
            quit.tag = _exitCommand;
            NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:name action:nil keyEquivalent:@""];
            item.submenu = menu;
            return item;
        }

        NSMenu* menuOf(const MenuEntry& entry)
        {
            NSMenu* menu = [[NSMenu alloc] initWithTitle:@(entry.text.c_str())];
            menu.delegate = _target;

            for (const MenuEntry& inner : entry.entries)
            {
                // The Mac has them in the program's menu.
                const bool isPrograms = inner.command == _aboutCommand || inner.command == _exitCommand;

                if (!isPrograms || inner.kind != MenuEntry::Kind::Item)
                {
                    [menu addItem:itemOf(inner)];
                }
            }

            if (menu.numberOfItems > 0 && menu.itemArray.lastObject.separatorItem)
            {
                [menu removeItemAtIndex:menu.numberOfItems - 1];
            }

            return menu;
        }

        NSMenuItem* itemOf(const MenuEntry& entry)
        {
            if (entry.kind == MenuEntry::Kind::Separator)
            {
                return NSMenuItem.separatorItem;
            }

            const bool isMenu = entry.kind == MenuEntry::Kind::Submenu;
            NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:@(entry.text.c_str())
                                                          action:isMenu ? nil : @selector(choose:)
                                                   keyEquivalent:@""];

            if (isMenu)
            {
                item.submenu = menuOf(entry);
            }
            else
            {
                item.target = _target;
                item.tag = entry.command;
                setShortcut(item, entry.command);
            }

            return item;
        }

        MCEditorMenuTarget* _target;
        uint32_t _aboutCommand;
        uint32_t _exitCommand;
    };
}

std::unique_ptr<MenuBar> makeMacMenuBar(MenuBar::State state, MenuBar::Chosen chosen, uint32_t aboutCommand,
                                        uint32_t exitCommand)
{
    return std::make_unique<MacMenuBar>(std::move(state), std::move(chosen), aboutCommand, exitCommand);
}
