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

/// <summary>
/// A stroke is where the pointer went, however many of its moves come in a round, and whatever tool was used before
/// (EB-213).
/// </summary>
TEST_CASE_ISOLATED("Editor window: a fast stroke takes all that the pointer went over")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Row = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The row.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "first": { "type": "Hangar", "at": [165, 180] },
    "second": { "type": "Hangar", "at": [180, 180] },
    "third": { "type": "Hangar", "at": [195, 180] }
  },
  "objectives": { "team 1": [{ "do": "destroy all enemies" }], "team 2": [{ "do": "destroy all enemies" }] }
}
)";

    // Select chosen first, as by Esc, is a mode that the Erase tool stays in.
    for (const auto& [name, before] :
         {std::pair{"window-fast", ""}, std::pair{"window-fast-after-select", "menu Tools > Erase\nkey Esc\n"}})
    {
        const MCEditorTestGame game(name);
        MakeOwnMap(game, Row);
        size_t left = 0;
        CHECK_EQ(SaidWith(game,
                          std::string(Open) + std::string(before) +
                              "menu Tools > Erase\n"
                              "press cell 165,180\n" +
                              std::string(Trigger) +
                              "release cell 195,180\n"
                              "key Cmd+S\n",
                          SDLK_KP_ENTER,
                          [&left](MainWindow& window)
                          {
                              left = window.mapDocument().map->objects.size();

                              for (const int32_t column : {180, 195})
                              {
                                  const SDL_FPoint pixel = window.mapPanel().pointOfCell(column, 180);
                                  SDL_Event event{};
                                  event.motion = {.type = SDL_EVENT_MOUSE_MOTION,
                                                  .x = pixel.x / window.density(),
                                                  .y = pixel.y / window.density()};
                                  SDL_PushEvent(&event);
                              }
                          }),
                 "");
        CHECK_EQ(left, size_t{2});
        MapDocument document;
        REQUIRE(document.openMissions() != nullptr);
        REQUIRE(document.openMap(game.MapPath(OwnMap), true));
        CHECK(document.map->objects.empty());
    }
}

/// <summary>Undo in a field is the field's, not the map's.</summary>
TEST_CASE_ISOLATED("Editor window: Undo leaves the map alone while a field has the keys")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-field-undo");
    MakeOwnMap(game, Mission);
    RunWindow(game, std::string(Open) + "key Cmd+Shift+F\n"
                                        "type hangar\n"
                                        "click piece Hangar\n"
                                        "click cell 180,189\n"
                                        "key Cmd+Shift+F\n"
                                        "type gate\n"
                                        "expect menu off Edit > Undo\n"
                                        "key Cmd+Z\n"
                                        "expect value #library-search gate\n"
                                        "key Esc\n"
                                        "key Esc\n"
                                        "menu Tools > Select\n"
                                        "expect menu on Edit > Undo\n"
                                        "key Cmd+Z\n"
                                        "expect menu off Edit > Undo\n"
                                        "expect menu on Edit > Redo\n");
}

/// <summary>The number keys paint what is selected with a terrain, and with Shift an overlay, as Windows' do.</summary>
TEST_CASE_ISOLATED("Editor window: the number keys choose the terrains and overlays")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-numbers");
    MakeOwnMap(game, Mission);
    RunWindow(game, std::string(Open) + "key 2\n"
                                        "expect tile on Grass\n"
                                        "key 3\n"
                                        "expect tile on Rough Grass\n"
                                        "click cell 180,189\n"
                                        "expect menu on Edit > Undo\n");
}

/// <summary>
/// The arrows go through an open list and change nothing: a kind passed over would take the settings of the one before with
/// it. Enter, a click and leaving the list choose; Escape doesn't.
/// </summary>
TEST_CASE_ISOLATED("Editor window: a list's choice counts once the list closes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Before = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The car.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "car": {
      "type": "Sedan", "at": [180, 180], "side": "team 2",
      "orders": { "do": "go to", "path": [[186, 186], [189, 192]], "delay": 7 }
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies", "description": "Leave none", "time limit": "5:00" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    const MCEditorTestGame game("window-lists");
    MakeOwnMap(game, Before);
    const std::map<std::string, std::string> before = FilesOf(game);
    RunWindow(game, std::string(Open) + "menu Mission > Objectives - Team 1\n"
                                        "click #row-0-kind-box\n"
                                        "key Down\n"
                                        "expect value #row-0-description-box Leave none\n"
                                        "key Esc\n"
                                        "expect value #row-0-description-box Leave none\n"
                                        "expect text #row-0-settings Time Limit: 5 min\n"
                                        "click #ok\n"
                                        "click cell 180,180 double\n"
                                        "expect text #title Sedan\n"
                                        "click #kind-box\n"
                                        "key Down\n"
                                        "key Down\n"
                                        "key Esc\n"
                                        "expect value #value-0-box 7\n"
                                        "expect text #value-2 )(\n"
                                        "click #ok\n"
                                        "key Cmd+S\n");
    CHECK_EQ(DifferentFiles(before, FilesOf(game)), "");

    RunWindow(game, std::string(Open) + "menu Mission > Objectives - Team 1\n"
                                        "click #row-0-kind-box\n"
                                        "key Down\n"
                                        "key Enter\n"
                                        "expect text #row-0-settings \n"
                                        "expect class #row-0-settings hidden\n"
                                        "expect text #caption Objectives - Team 1\n"
                                        // Left for another field.
                                        "choose #row-1-kind-box Destroy Units\n"
                                        "click #row-1-kind-box\n"
                                        "key Down\n"
                                        "click #row-0-description-box\n"
                                        "expect value #row-1-description-box Destroy Buildings\n"
                                        "key Esc\n");
}

/// <summary>An event a condition waits for that is gone stays gone when its list is only looked through.</summary>
TEST_CASE_ISOLATED("Editor window: a list without a choice has none after Escape")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Waiting = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The car.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "events": {
    "first": { "when": { "time": "1:00" }, "do": { "alarm": "on" } },
    "second": { "when": { "after": "first" }, "do": { "alarm": "off" } },
    "third": { "when": { "time": "2:00" }, "do": { "alarm": "on" } }
  },
  "objectives": { "team 1": [{ "do": "destroy all enemies" }], "team 2": [{ "do": "destroy all enemies" }] }
}
)";
    const MCEditorTestGame game("window-event-list");
    MakeOwnMap(game, Waiting);
    RunWindow(game,
              std::string(Open) + "menu Mission > Events...\n"
                                  "expect value #name-box first\n"
                                  "key Del\n"
                                  "expect value #name-box second\n"
                                  "click line #when has happened\n"
                                  "key Enter\n"
                                  "expect text #title When\n"
                                  "expect class #ok off\n"
                                  "click #setting-0-box\n"
                                  "key Up\n"
                                  "key Esc\n"
                                  "expect class #ok off\n"
                                  "click #setting-0-box\n"
                                  "key Up\n"
                                  "key Enter\n"
                                  "expect class #ok push\n"
                                  "expect text #finding third\n"
                                  "key Esc\n"
                                  "answer yes\n"
                                  "key Esc\n",
              "message: Close without keeping the changes to the events?\n");
}

/// <summary>A number pasted with what isn't a digit in it keeps its digits, and none is cut off for the others' room.</summary>
TEST_CASE_ISOLATED("Editor window: a number pasted with a comma keeps its size")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Raid = R"({
  "format": 1,
  "kind": "solo",
  "title": "Mine",
  "drop zones": [[176, 66], [182, 66], [188, 66]],
  "units": { "first": { "type": "Mad Cat A", "at": [180, 180], "side": "enemy" } },
  "objectives": [{ "do": "destroy all enemies" }]
}
)";
    const MCEditorTestGame game("window-comma");
    game.TakeUnitArchive();
    MakeOwnMap(game, Raid);
    RunWindow(game, std::string(Open) + "menu Mission > Starting Force...\n"
                                        "type machine gun\n"
                                        "key Enter\n"
                                        "click #number\n"
                                        "key Cmd+A\n"
                                        "type 1,000\n"
                                        "expect value #number 1000\n"
                                        "expect text #given 1000\n"
                                        "key Cmd+A\n"
                                        "type 5,000\n"
                                        "expect value #number 1000\n"
                                        "key Esc\n");
}

/// <summary>A field emptied by a paste that has nothing for it is empty for its box too.</summary>
TEST_CASE_ISOLATED("Editor window: a field that a line's end is pasted over is empty")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-line-end");
    MakeOwnMap(game, Mission);
    CHECK_EQ(SaidWith(game,
                      std::string(Open) + "menu Mission > Objectives - Team 1\n"
                                          "click #row-0-description-box\n"
                                          "key Cmd+A\n"
                                          "key F5\n"
                                          "click #ok\n"
                                          "answer no\n"
                                          "menu File > Exit\n",
                      SDLK_F5,
                      [](MainWindow&)
                      {
                          SDL_Event event{};
                          event.text = {.type = SDL_EVENT_TEXT_INPUT, .text = "\n"};
                          SDL_PushEvent(&event);
                      }),
             "message: Save changes to mine?\n");
}

/// <summary>A delay that no order can have is the longest there is, not what's left of it in a smaller number.</summary>
TEST_CASE("Editor window: an order's delay is at most the longest there is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-delay");
    MapDocument document;
    const MCMissionReading reading = MCReadMission(Mission);
    MCEditorPlay::MakeMap(document, reading.Mission);
    NumberParameter delay;

    const auto saved = [&](const char* typed)
    {
        NumberEdit edit(delay);
        edit.setText(typed);
        REQUIRE(edit.save(*document.map));
        return static_cast<int64_t>(delay.value);
    };

    CHECK_EQ(saved("60"), int64_t{60});
    CHECK_EQ(saved("9999"), int64_t{MCMissionLimit::DelaySeconds});
    CHECK_EQ(saved("10000"), int64_t{MCMissionLimit::DelaySeconds});
    CHECK_EQ(saved("4294967296"), int64_t{MCMissionLimit::DelaySeconds});
    CHECK_EQ(saved("99999999999999999999"), int64_t{MCMissionLimit::DelaySeconds});
}

/// <summary>A listed file's name is no more of a map's than one typed: it has as many characters as the longest of the game's own maps at most.</summary>
TEST_CASE("Editor window: a name over sixteen characters is refused, from the list too")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("save-long");
    CHECK(saveNameOf("farmyard_at_noon").refusal.IsEmpty());
    const SaveName refused = saveNameOf("farmyard_for_four");
    CHECK(refused.path.IsEmpty());
    CHECK(std::string(refused.refusal.GetString()).contains("16"));
}

/// <summary>The Open box shows the picture of the map it names, whatever the box before it showed.</summary>
TEST_CASE_ISOLATED("Editor window: the Open box shows its own map's picture after one that was cancelled")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-open-picture");
    game.TakeStockMap("Achilles");
    MakeOwnMap(game, Mission);
    const auto picturedAs = [&game](const std::string& before, const char* file)
    {
        const std::filesystem::path picture = game.DataFolder() / file;
        CHECK_EQ(SaidBy(game, before + std::format("menu File > Open...\n"
                                                   "type mine\n"
                                                   "expect text #open-size x\n"
                                                   "picture {}\n"
                                                   "key Esc\n",
                                                   picture.string())),
                 "");
        return MCEditorTestFiles::Bytes(picture);
    };

    const std::string first = picturedAs(Open.data(), "first.png");
    const std::string second = picturedAs(std::string(Open) + std::format("menu File > Open...\n"
                                                                          // As many letters, each of which picks a map.
                                                                          "type achi\n"
                                                                          "expect text #open-size x\n"
                                                                          "picture {}\n"
                                                                          "key Esc\n",
                                                                          (game.DataFolder() / "other.png").string()),
                                          "second.png");
    CHECK(first == second);
}

/// <summary>A finished map whose files have what the editor can't keep says so as it opens, and nothing for one of its own.</summary>
TEST_CASE_ISOLATED("Editor window: a finished map says what a copy of it will not have")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-finished");
    game.TakeMapArchive();
    game.TakeUnitArchive();
    game.TakeRoomFiles();
    RunWindow(game,
              "menu File > Open...\n"
              "type arena\n"
              "answer ok\n"
              "key Enter\n"
              "menu File > Exit\n",
              "message: You can edit this map and save it with a new name. The original does not change.\n\nThe editor "
              "cannot read all of the map's script. When you save the map, some events, objectives or unit orders can "
              "be lost.\n\nThe Problems list (View > Problems) shows each difference.\n");
}

/// <summary>
/// Over the map the tool's pointer shows, drawn into it, and the system's is hidden; everywhere else only the system's.
/// </summary>
TEST_CASE_ISOLATED("Editor window: one pointer shows at a time")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-pointer");
    game.TakeMapArchive();
    RunWindow(game, "menu File > Open...\n"
                    "type achilles\n"
                    "key Enter\n"
                    "move 500,400\n"
                    "expect pointer map\n"
                    "menu Tools > Drag View\n"
                    "expect pointer map\n"
                    "press 500,400\n"
                    "move 520,420\n"
                    "expect pointer map\n"
                    "release 520,420\n"
                    "menu Tools > Select Area\n"
                    "move 500,400\n"
                    "expect pointer map\n"
                    "move #tactical-view\n"
                    "expect pointer system\n"
                    "move 500,400\n"
                    "expect pointer map\n"
                    // Back at the same place.
                    "move #tactical-view\n"
                    "expect pointer system\n"
                    "move 500,400\n"
                    "expect pointer map\n"
                    "click 500,400 right\n"
                    "expect pointer system\n"
                    "key Esc\n"
                    "move 510,400\n"
                    "expect pointer map\n"
                    // A building picked shows on the ground alone.
                    "key Cmd+Shift+F\n"
                    "type hangar\n"
                    "click piece Hangar\n"
                    "move cell 180,180\n"
                    "expect pointer map\n"
                    "key Esc\n"
                    "menu File > Exit\n");
}

/// <summary>Two fingers on a trackpad zoom the map a step at a time, and what is under the pointer stays there.</summary>
TEST_CASE_ISOLATED("Editor window: a pinch zooms the map where the pointer is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("window-pinch");
    game.TakeMapArchive();
    RunWindow(game, "menu File > Open...\n"
                    "type achilles\n"
                    "key Enter\n"
                    "move 500,400\n"
                    "expect text #place-cell Cell 163, 167\n"
                    "move 600,400\n"
                    "expect text #place-cell Cell 166, 165\n"
                    // Not far enough for a step.
                    "pinch 500,400 1.2\n"
                    "move 600,400\n"
                    "expect text #place-cell Cell 166, 165\n"
                    "pinch 500,400 1.6\n"
                    "move 600,400\n"
                    "expect text #place-cell Cell 164, 166\n"
                    "move 500,400\n"
                    "expect text #place-cell Cell 163, 167\n"
                    "pinch 500,400 0.6\n"
                    "pinch 500,400 0.6\n"
                    "move 600,400\n"
                    "expect text #place-cell Cell 169, 162\n"
                    "move 500,400\n"
                    "expect text #place-cell Cell 163, 167\n"
                    // The fingers further apart than the last step, and a little back: it stays.
                    "pinch 500,400 1.6\n"
                    "pinch 500,400 1.6\n"
                    "pinch 500,400 1.5,0.88\n"
                    "expect menu off View > Zoom In\n"
                    // Not in the middle of a drag.
                    "menu Tools > Select Area\n"
                    "press 500,400\n"
                    "pinch 500,400 0.5\n"
                    "release 500,400\n"
                    "expect menu off View > Zoom In\n"
                    // The Zoom Out tool knows of a zoom made another way.
                    "menu Tools > Zoom Out\n"
                    "pinch 500,400 0.5\n"
                    "pinch 500,400 1.6\n"
                    "click 500,400\n"
                    "expect menu on View > Zoom In\n"
                    "expect menu on View > Zoom Out\n"
                    "menu File > Exit\n");
}

#endif
