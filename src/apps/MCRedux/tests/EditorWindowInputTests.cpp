// Port-only (Redux HD): what the map editor's window of the systems without MFC (src/apps/MCEditor/window) does with input
// that comes faster than it draws, and with the keys where they mean something else than in the menus. Built as
// EditorWindowTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/Objective.h"
#include "../../MCEditor/ParameterEdit.h"
#include "../../MCEditor/SaveName.h"
#include "../../MCEditor/window/MainWindow.h"

#include <SDL3/SDL.h>

#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <utility>

namespace
{
    using namespace MCEditorWindowRun;

    /// <summary>A vehicle with an order that can be accepted, near the middle, where the view starts.</summary>
    constexpr std::string_view Mission = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The car.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": { "car": { "type": "Sedan", "at": [180, 180], "side": "team 2", "orders": { "do": "none" } } },
  "objectives": { "team 1": [{ "do": "destroy all enemies" }], "team 2": [{ "do": "destroy all enemies" }] }
}
)";

    constexpr std::string_view Open = "menu File > Open...\n"
                                      "type mine\n"
                                      "key Enter\n"
                                      "expect title mine\n";

    /// <summary>The key that <see cref="Together"/> waits for, which the scripts press for nothing else.</summary>
    constexpr std::string_view Trigger = "key Keypad Enter\n";

    void PushKey(SDL_Keycode key, SDL_Keymod held = SDL_KMOD_NONE)
    {
        for (const bool isDown : {true, false})
        {
            SDL_Event event{};
            event.key = {.type = isDown ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP,
                         .scancode = SDL_GetScancodeFromKey(key, nullptr),
                         .key = key,
                         .mod = held,
                         .down = isDown};
            SDL_PushEvent(&event);
        }
    }

    /// <summary>
    /// Has more input come in the same round as a key's: a script's steps have a round each, and a slow frame has several.
    /// </summary>
    class Together
    {
    public:
        Together(SDL_Keycode key, std::function<void(MainWindow&)> push) : _key(key), _push(std::move(push)) {}
        ~Together() { SDL_RemoveEventWatch(&Together::Seen, this); }
        Together(const Together&) = delete;
        Together& operator=(const Together&) = delete;

        /// <summary>To call as the window opens.</summary>
        void Watch(MainWindow& window)
        {
            _window = &window;
            SDL_AddEventWatch(&Together::Seen, this);
        }

    private:
        static bool SDLCALL Seen(void* self, SDL_Event* event)
        {
            auto& together = *static_cast<Together*>(self);

            // Its release is behind it, so what is pushed here comes between them.
            if (event->type == SDL_EVENT_KEY_UP && event->key.key == together._key &&
                !std::exchange(together._isDone, true))
            {
                together._push(*together._window);
            }

            return true;
        }

        SDL_Keycode _key;
        std::function<void(MainWindow&)> _push;
        MainWindow* _window = nullptr;
        bool _isDone = false;
    };

    /// <summary>Runs <paramref name="script"/> with what <paramref name="push"/> sends right after <paramref name="key"/>.</summary>
    std::string SaidWith(const MCEditorTestGame& game, const std::string& script, SDL_Keycode key,
                         std::function<void(MainWindow&)> push)
    {
        Together together(key, std::move(push));
        return SaidBy(game, script, {.isDark = true, .whenOpen = [&](MainWindow& window) { together.Watch(window); }});
    }
}

/// <summary>A box that's done gets nothing more of the round's input: a second Enter, or Escape after it.</summary>
TEST_CASE_ISOLATED("Editor window: a box that's done takes no more keys or clicks")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-done");
    MakeOwnMap(game, Mission);
    const std::string settings = std::string(Open) + "click cell 180,180 double\n"
                                                     "expect text #title Sedan\n";
    const std::string changed = "click #script\n"
                                "type guard\n";
    const std::string closed = "expect menu on File > Save...\n"
                               "answer no\n"
                               "menu File > Exit\n";
    const std::string asked = "message: Save changes to mine?\n";

    CHECK_EQ(SaidWith(game, settings + changed + std::string(Trigger) + closed, SDLK_KP_ENTER,
                      [](MainWindow&) { PushKey(SDLK_RETURN); }),
             asked);
    CHECK_EQ(SaidWith(game, settings + changed + std::string(Trigger) + closed, SDLK_KP_ENTER,
                      [](MainWindow&) { PushKey(SDLK_ESCAPE); }),
             asked);
    CHECK_EQ(SaidBy(game, settings + changed + "click #ok double\n" + closed), asked);
}

/// <summary>
/// A pick on the map that ends lets nothing more of the round's input at the map: Space takes another tool, and Undo right
/// after it would take the unit whose settings wait.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a pick that's done takes no more keys")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-pick-done");
    game.TakeUnitArchive();
    MakeOwnMap(game, Mission);
    CHECK_EQ(SaidWith(game,
                      std::string(Open) + "key Cmd+Shift+F\n"
                                          "type harasser\n"
                                          "click piece Harasser\n"
                                          "click cell 180,189\n"
                                          "key Esc\n"
                                          "menu Tools > Select\n"
                                          "click cell 180,189 double\n"
                                          "expect text #title Harasser\n"
                                          "choose #kind-box Go To\n"
                                          "click #value-2-box\n"
                                          "expect status path\n"
                                          "key Space\n"
                                          "expect text #title Harasser\n"
                                          "key Esc\n"
                                          "expect menu on Edit > Undo\n"
                                          "expect menu off Edit > Redo\n",
                      SDLK_SPACE, [](MainWindow&) { PushKey(SDLK_Z, SDL_KMOD_LGUI | SDL_KMOD_LCTRL); }),
             "");
}

/// <summary>What a stroke has done so far is asked about as the window closes, and no other command comes in its middle.</summary>
TEST_CASE_ISOLATED("Editor window: a stroke under way isn't lost as the window closes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string stroke = std::string(Open) + "key Cmd+Shift+F\n"
                                                   "type hangar\n"
                                                   "click piece Hangar\n"
                                                   "press cell 180,189\n";
    const std::string message = "message: Save changes to mine?\n";
    std::map<std::string, std::string> quit;

    {
        const MCEditorTestGame game("window-stroke");
        MakeOwnMap(game, Mission);
        // Save waits for the button, as in Windows' editor.
        CHECK_EQ(SaidBy(game, stroke + "key Cmd+S\n"
                                       "answer cancel\n"
                                       "menu File > Exit\n"
                                       "expect menu on Edit > Undo\n"
                                       "release cell 180,189\n"
                                       "menu Edit > Undo\n"
                                       "press cell 180,189\n"
                                       "answer yes\n"
                                       "menu File > Exit\n"),
                 message + message);
        quit = FilesOf(game);
    }

    const MCEditorTestGame game("window-stroke-saved");
    MakeOwnMap(game, Mission);
    RunWindow(game, stroke + "release cell 180,189\n"
                             "key Cmd+S\n");
    CHECK_EQ(DifferentFiles(quit, FilesOf(game)), "");
}

#endif
