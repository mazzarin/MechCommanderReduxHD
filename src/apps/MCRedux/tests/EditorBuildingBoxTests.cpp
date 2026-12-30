// Port-only (Redux HD): a building's settings, apart from their windows (BuildingSettingsEdit.h) and in the window of the
// systems without MFC (window/BuildingBoxes.h), and its side from its menu. Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/BuildingLooks.h"
#include "../../MCEditor/BuildingSettingsEdit.h"
#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorObject.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/MissionForceText.h"
#include "../../MCEditor/ObjectLibrary.h"
#include "../../MCEditor/UndoList.h"
#include "mission/MCMissionSource.h"

#include <format>
#include <string>

namespace
{
    using namespace MCEditorWindowRun;

    /// <summary>
    /// A power station with a turret of its own and a turret control with another, near the middle, where the view starts.
    /// </summary>
    constexpr std::string_view Mission = R"MAP({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The power station.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "station": { "type": "Main Power (Off)", "at": [176, 170], "side": "team 2", "controls": ["lone gun", "guns"] },
    "lone gun": { "type": "Laser Turret", "at": [186, 176], "side": "team 2" },
    "guns": { "type": "Turret Control", "at": [176, 186], "side": "team 2", "controls": ["gun"] },
    "gun": { "type": "Laser Turret", "at": [186, 186], "side": "team 2" },
    "lights": { "type": "Runway Lights", "at": [164, 186], "animation": 3 },
    "gate": { "type": "Gate", "at": [164, 170] }
  },
  "units": { "car": { "type": "Harasser", "at": [182, 180], "side": "team 1", "orders": { "do": "none" } } },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)MAP";

    constexpr POINT Station = {176, 170};
    constexpr POINT Control = {176, 186};
    constexpr POINT LoneGun = {186, 176};
    constexpr POINT Gun = {186, 186};
    constexpr POINT Gate = {164, 170};
    constexpr POINT Car = {182, 180};

    /// <summary>A solo mission with buildings to capture: one gives something, and one is left alone.</summary>
    constexpr std::string_view Raid = R"MAP({
  "format": 1,
  "kind": "solo",
  "title": "Raid",
  "drop zones": [[100, 100]],
  "buildings": {
    "store": { "type": "Farmhouse", "at": [176, 170], "salvage": { "Laser": 2 } },
    "bunker": { "type": "Resource Bunker (Full)", "at": [176, 186], "left alone": true },
    "gun": { "type": "Laser Turret", "at": [186, 186], "side": "enemy" }
  },
  "units": { "first": { "type": "Mad Cat A", "at": [120, 120], "side": "enemy" } },
  "objectives": [{ "do": "destroy all enemies" }]
}
)MAP";

    constexpr POINT Store = {176, 170};

    struct OpenMap : OwnGameOpen
    {
        explicit OpenMap(const char* name, std::string_view mission = Mission) : OwnGameOpen(name, mission) {}

        EditorObject& Get(std::string_view name)
        {
            for (const std::list<EditorObject*>* const objects : {&Map().objects, &Map().movers})
            {
                if (const auto found = std::ranges::find(*objects, name, &EditorObject::name); found != objects->end())
                {
                    return **found;
                }
            }

            REQUIRE(false);
            return *Map().objects.front();
        }
    };

    std::string TextOf(const std::vector<CString>& lines)
    {
        std::string text;
        std::ranges::for_each(lines, [&text](const CString& line) { text += std::string(line.GetString()) + ","; });
        return text;
    }

    std::optional<int32_t> SideOf(const MCMissionSource& mission, std::string_view building)
    {
        const auto found = mission.FindBuilding(building);
        REQUIRE(found.has_value());
        return found->get().Side;
    }
}

/// <summary>
/// A side chosen in a building's menu: a control's turrets go with it, what a power station feeds doesn't; and each is a step
/// to undo.
/// </summary>
TEST_CASE_ISOLATED("Building settings: a side chosen in the menu goes to a control's turrets, not a power station's")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string stationToTeam1 = std::format("click cell {},{} right\nclick \"Team 1\"\n", Station.x, Station.y);
    const MCMissionSource station = SavedBy("building-side-station", Mission, stationToTeam1);
    CHECK(SideOf(station, "station") == MCMapSide::Team1);
    CHECK(SideOf(station, "lone gun") == MCMapSide::Team2);
    CHECK(SideOf(station, "guns") == MCMapSide::Team2);

    const MCMissionSource control =
        SavedBy("building-side-control", Mission,
                std::format("click cell {},{} right\nclick \"Team 1\"\n", Control.x, Control.y));
    CHECK(SideOf(control, "guns") == MCMapSide::Team1);
    // Without one of its own: its control's.
    CHECK(!SideOf(control, "gun").has_value());
    CHECK(SideOf(control, "station") == MCMapSide::Team2);

    const MCMissionSource undone =
        SavedBy("building-side-undo", Mission,
                stationToTeam1 + "expect menu on Edit > Undo\nkey Cmd+Z\nexpect menu off Edit > Undo\n");
    CHECK(SideOf(undone, "station") == MCMapSide::Team2);
}

/// <summary>
/// The Link tool gives a power station a control's turret, which keeps its control; the Unlink tool takes the station's own
/// turret from it. Each is a step to undo, and the map is saved so.
/// </summary>
TEST_CASE_ISOLATED("Building settings: the pointer links a turret to a power station, and unlinks one")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    using Names = std::vector<std::string>;
    const auto controlledBy = [](const MCMissionSource& mission, std::string_view name)
    {
        const auto found = mission.FindBuilding(name);
        REQUIRE(found.has_value());
        Names controls = found->get().Controls;
        std::ranges::sort(controls);
        return controls;
    };

    const std::string steps = std::format("menu Tools > Link Buildings\n"
                                          "click cell {},{}\n"
                                          "click cell {},{}\n"
                                          "menu Tools > Unlink Buildings\n"
                                          "click cell {},{}\n",
                                          Station.x, Station.y, Gun.x, Gun.y, LoneGun.x, LoneGun.y);
    const MCMissionSource linked = SavedBy("building-links", Mission, steps);
    CHECK((controlledBy(linked, "station") == Names{"gun", "guns"}));
    CHECK((controlledBy(linked, "guns") == Names{"gun"}));

    const MCMissionSource undone = SavedBy("building-links-undo", Mission, steps + "key Cmd+Z\n");
    CHECK((controlledBy(undone, "station") == Names{"gun", "guns", "lone gun"}));
}

/// <summary>
/// A right click links too, from either building: a turret to the control or the power station clicked next, or the
/// buildings clicked next to a control, till Escape. With the Link tool the first click can be on either as well. Remove
/// Links takes all of a building's away in one step to undo.
/// </summary>
TEST_CASE_ISOLATED("Building settings: a building's menu links it, from either end, and removes its links")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    using Names = std::vector<std::string>;
    const auto controlledBy = [](const MCMissionSource& mission, std::string_view name)
    {
        const auto found = mission.FindBuilding(name);
        REQUIRE(found.has_value());
        Names controls = found->get().Controls;
        std::ranges::sort(controls);
        return controls;
    };

    const auto menuOf = [](POINT cell, std::string_view item)
    { return std::format("click cell {},{} right\nclick \"{}\"\n", cell.x, cell.y, item); };
    const auto clickOn = [](POINT cell) { return std::format("click cell {},{}\n", cell.x, cell.y); };
    constexpr std::string_view ToThis = "Link Buildings to This";
    constexpr std::string_view ToControl = "Link to a Control or Power Station";
    constexpr std::string_view Remove = "Remove Links";

    // The control's own turret to the station, then the station takes the next click too.
    const MCMissionSource fromGun =
        SavedBy("building-link-from-gun", Mission, menuOf(Gun, ToControl) + clickOn(Station) + "key Esc\n");
    CHECK((controlledBy(fromGun, "station") == Names{"gun", "guns", "lone gun"}));
    CHECK((controlledBy(fromGun, "guns") == Names{"gun"}));

    const std::string fromStation = menuOf(LoneGun, Remove) + menuOf(Station, ToThis) + clickOn(Gun) +
                                    clickOn(LoneGun) + "key Esc\n" + clickOn(Gun);
    const MCMissionSource linked = SavedBy("building-link-from-station", Mission, fromStation);
    CHECK((controlledBy(linked, "station") == Names{"gun", "guns", "lone gun"}));

    // The turret first with the tool itself, and a turret that has no use for a gate.
    const MCMissionSource either =
        SavedBy("building-link-either", Mission,
                "menu Tools > Link Buildings\n" + clickOn(LoneGun) + clickOn(Gate) + clickOn(Control) + "key Esc\n");
    CHECK((controlledBy(either, "guns") == Names{"gun", "lone gun"}));
    CHECK((controlledBy(either, "station") == Names{"guns", "lone gun"}));

    // What it controls, and what it's controlled by.
    const std::string bare = menuOf(Control, Remove);
    const MCMissionSource removed = SavedBy("building-link-removed", Mission, bare);
    CHECK(controlledBy(removed, "guns").empty());
    CHECK((controlledBy(removed, "station") == Names{"lone gun"}));

    const MCMissionSource undone = SavedBy("building-link-removed-undo", Mission, bare + "key Cmd+Z\n");
    CHECK((controlledBy(undone, "guns") == Names{"gun"}));
    CHECK((controlledBy(undone, "station") == Names{"guns", "lone gun"}));
}

/// <summary>A building's menu has just the links it can have, and none to remove when it has none.</summary>
TEST_CASE_ISOLATED("Building settings: a building's menu has the links it can have")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const OwnGame own("building-link-menus", Mission);
    const auto menuAt = [](POINT cell, std::string_view items)
    { return std::format("click cell {},{} right\n{}key Esc\n", cell.x, cell.y, items); };
    const auto has = [](std::string_view item) { return std::format("expect text #popup {}\n", item); };
    RunWindow(own.Game, OpenedAndSaved(
                            menuAt(Station, has("Link Buildings to This") + has("Remove Links")) +
                            menuAt(Gun, has("Link to a Control or Power Station") + has("Remove Links")) +
                            menuAt(Control, has("Link Buildings to This") + has("Link to a Control or Power Station")) +
                            menuAt(Gate, has("Link to a Control or Power Station"))));
}

/// <summary>
/// A double click on a building opens its settings, as on a unit, with the Select tool alone: with the Link tool the two
/// clicks take a control and let it go. One on a building without settings opens nothing.
/// </summary>
TEST_CASE_ISOLATED("Building settings: a double click on a building opens them")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCMissionSource named = SavedBy("building-double-click", Mission,
                                          std::format("click cell {},{} double\n"
                                                      "expect text #caption Building Settings - Main Power (Off)\n"
                                                      "type The plant\nkey Enter\n"
                                                      "menu Tools > Link Buildings\n"
                                                      "click cell {},{} double\n"
                                                      "expect menu checked Tools > Link Buildings\n"
                                                      "key Esc\n",
                                                      Station.x, Station.y, Control.x, Control.y));
    CHECK_EQ(named.FindBuilding("station")->get().Label, "The plant");

    // A unit's leaves what is selected as its first click did: with Shift, the turret alone.
    const MCMissionSource left = SavedBy("building-double-unit", Mission,
                                         std::format("click cell {},{}\n"
                                                     "hold Shift\n"
                                                     "click cell {},{}\n"
                                                     "click cell {},{} double\n"
                                                     "hold none\n"
                                                     "key Esc\n"
                                                     "key Del\n",
                                                     Car.x, Car.y, LoneGun.x, LoneGun.y, Car.x, Car.y));
    CHECK_EQ(left.Units.size(), size_t{1});
    CHECK(!left.FindBuilding("lone gun").has_value());
}

/// <summary>
/// Delete erases the building clicked on a map just opened, before any other tool was used, and after a building's button
/// was let go; the other tools' commands work on it there too, and none takes its tool (EB-212).
/// </summary>
TEST_CASE_ISOLATED("Editor window: Delete erases the building clicked on a map just opened")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string erase =
        std::format("click cell {},{}\nkey Del\nexpect menu checked Tools > Select\n", LoneGun.x, LoneGun.y);
    CHECK(!SavedBy("building-erase-first", Mission, erase).FindBuilding("lone gun").has_value());
    const std::string others = std::format("click cell {},{}\n"
                                           "menu Tools > Damage\n"
                                           "expect menu checked Tools > Select\n"
                                           "menu Tools > Rotate\n"
                                           "expect menu checked Tools > Select\n",
                                           LoneGun.x, LoneGun.y);
    CHECK(SavedBy("building-damage-first", Mission, others).FindBuilding("lone gun").has_value());
    const std::string pieceLetGo = "key Cmd+Shift+F\ntype hangar\nclick piece Hangar\nclick piece Hangar\n";
    CHECK(!SavedBy("building-erase-after-piece", Mission, pieceLetGo + erase).FindBuilding("lone gun").has_value());
}

/// <summary>
/// What a building has to set: a name where the game shows one, an animation where its type has some; a unit nothing.
/// </summary>
TEST_CASE("Building settings: a building has a name or animations, as its type")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("building-types");
    CHECK(!BuildingSettingsEdit::isFor(open.Map(), open.Get("car")));
    CHECK(BuildingSettingsEdit::isFor(open.Map(), open.Get("gun")));

    // An area's flag, whose type the game names.
    constexpr POINT Area = {188, 194};
    open.Map().addAreaFlag(Area.x, Area.y);
    const EditorObject* const flag = open.Map().areaFlagAt(Area.x, Area.y);
    REQUIRE(flag != nullptr);
    CHECK(objectLibrary->hasLabel(flag->id));
    CHECK(!BuildingSettingsEdit::isFor(open.Map(), *flag));

    const BuildingSettingsEdit plant(open.Map(), open.Get("station"));
    CHECK_EQ(std::string(plant.title().GetString()), "Building Settings - Main Power (Off)");
    CHECK(plant.hasName());
    CHECK(plant.hasAnimations());
    CHECK_EQ(TextOf(plant.animations()), "None,Starts,Operates,Stops,");
    CHECK_EQ(plant.gameName(), -1);
    CHECK(TextOf(plant.gameNames()).starts_with("Base Headquarters,Base Main Power,Camp Headquarters,"));

    const BuildingSettingsEdit gun(open.Map(), open.Get("gun"));
    CHECK(gun.hasName());
    CHECK(!gun.hasAnimations());

    BuildingSettingsEdit lights(open.Map(), open.Get("lights"));
    CHECK_EQ(TextOf(lights.animations()), "None,1,2,3,");
    CHECK_EQ(lights.animation, 3);
}

/// <summary>
/// 1998's routine names no gate: its box offers none of the game's names, and one typed is its own, not one of those.
/// </summary>
TEST_CASE("Building settings: a gate has a name of its own, none of the game's")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("building-gate");
    EditorObject& building = open.Get("gate");
    BuildingSettingsEdit gate(open.Map(), building);
    CHECK(gate.hasName());
    CHECK(!gate.hasGameNames());
    CHECK(gate.gameNames().empty());
    gate.name = "Sensor Power";
    CHECK_EQ(gate.gameName(), -1);
    gate.chooseGameName(0);
    CHECK_EQ(std::string(gate.name.GetString()), "Sensor Power");
    CHECK(gate.accept().IsEmpty());
    CHECK_EQ(building.label, "Sensor Power");

    // A save has it as a name of the map's, and another building's as the game's.
    open.Get("station").label = "Sensor Power";
    const BuildingLooks looks = buildingLooksOf(open.Map());
    CHECK_EQ(looks.labels.size(), size_t{1});
    CHECK_EQ(looks.calls.size(), size_t{2});
    BuildingSettingsEdit station(open.Map(), open.Get("station"));
    CHECK(station.hasGameNames());
    CHECK(station.gameName() >= 0);
}

/// <summary>
/// A name typed or chosen among the game's, and an animation: one step to undo for both, and none for a box left as it was. A
/// name the mission's text can't have is refused, by the text's own check.
/// </summary>
TEST_CASE("Building settings: a name and an animation are one step to undo, and a name the text can't have is refused")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("building-settings");
    EditorObject& station = open.Get("station");
    const std::string before = open.Text();
    REQUIRE(!undoList->canUndo());

    // As it is, even with the text of a letter that the window can't show.
    station.label = "\u0420";
    CHECK(BuildingSettingsEdit(open.Map(), station).accept().IsEmpty());
    CHECK_EQ(station.label, "\u0420");
    station.label.clear();
    CHECK(!undoList->canUndo());

    BuildingSettingsEdit edit(open.Map(), station);

    for (const char* const wrong : {"The \"Reactor\"", "Reactor\tOne"})
    {
        edit.name = wrong;
        edit.animation = 2;
        CHECK_EQ(std::string(edit.accept().GetString()),
                 "The mission file cannot have this name. Type a different name, without quotation marks.");
        CHECK_EQ(open.Text(), before);
    }

    edit.name = "  R\xe9"
                "acteur ";
    CHECK(edit.accept().IsEmpty());
    CHECK_EQ(station.label, "R\u00e9"
                            "acteur");
    CHECK_EQ(station.animation, 2);
    REQUIRE(undoList->undoName() != nullptr);
    CHECK_EQ(*undoList->undoName(), "Building Settings");
    const std::string after = open.Text();
    CHECK(after.contains("\"animation\": 2"));
    undoList->undo();
    CHECK_EQ(open.Text(), before);
    CHECK(!undoList->canUndo());
    undoList->redo();
    CHECK_EQ(open.Text(), after);

    // One of the game's, chosen; and typed in small letters, the game shows its own.
    BuildingSettingsEdit named(open.Map(), station);
    CHECK_EQ(std::string(named.name.GetString()), "R\xe9"
                                                  "acteur");
    CHECK_EQ(named.gameName(), -1);
    named.chooseGameName(1);
    CHECK_EQ(std::string(named.name.GetString()), "Base Main Power");
    CHECK_EQ(named.gameName(), 1);
    named.name = "camp headquarters";
    CHECK_EQ(named.gameName(), 2);
    named.chooseGameName(-1);
    CHECK_EQ(std::string(named.name.GetString()), "camp headquarters");

    // Blank again, it's its type's, and none starts.
    named.name = " ";
    named.animation = 0;
    CHECK(named.accept().IsEmpty());
    CHECK_EQ(open.Text(), before);
}

/// <summary>
/// The box in the window gives the building what the settings do: opened from its menu, its name typed or chosen, its animation
/// chosen; what its type hasn't is grey; and the map is saved with them.
/// </summary>
TEST_CASE_ISOLATED("Building settings: what is set in the window is saved as the settings' own")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCMissionSource byWindow =
        SavedBy("building-window", Mission,
                std::format("click cell {0},{1} right\n"
                            "click \"Building Settings\"\n"
                            "expect text #caption Building Settings - Main Power (Off)\n"
                            "choose #game-name-box Sensor Power\n"
                            "expect value #building-name-box Sensor Power\n"
                            "key Esc\n"
                            "expect menu off Edit > Undo\n"
                            "click cell {0},{1} right\n"
                            "click \"Building Settings\"\n"
                            // It has the keys as the box opens.
                            "type The \"Reactor\"\n"
                            "choose #animation-box Operates\n"
                            "answer ok\n"
                            "click \"OK\"\n"
                            "expect message Type a different name\n"
                            "type Reactor\n"
                            "key Enter\n"
                            "expect menu on Edit > Undo\n"
                            // Another's, undone and done again.
                            "click cell {2},{3} right\n"
                            "click \"Building Settings\"\n"
                            "expect class #animation-box off\n"
                            "choose #game-name-box Gate Turret Control\n"
                            "key Enter\n"
                            "key Cmd+Z\n"
                            "expect menu on Edit > Redo\n"
                            "key Cmd+Y\n"
                            // A gate has a name, but none of the game's.
                            "click cell {4},{5} right\n"
                            "click \"Building Settings\"\n"
                            "expect class #game-name-box off\n"
                            "type North Gate\n"
                            "key Enter\n",
                            Station.x, Station.y, Control.x, Control.y, Gate.x, Gate.y),
                "message: The mission file cannot have this name. Type a different name, without quotation marks.\n");

    OpenMap open("building-own");
    BuildingSettingsEdit station(open.Map(), open.Get("station"));
    station.name = "Reactor";
    station.animation = 2;
    REQUIRE(station.accept().IsEmpty());
    BuildingSettingsEdit control(open.Map(), open.Get("guns"));
    control.name = "Gate Turret Control";
    REQUIRE(control.accept().IsEmpty());
    BuildingSettingsEdit gate(open.Map(), open.Get("gate"));
    gate.name = "North Gate";
    REQUIRE(gate.accept().IsEmpty());
    CHECK_EQ(MCMissionText(byWindow), open.Text());
}

/// <summary>
/// The parts for its capture are a building's that can be captured, in a solo mission: nobody gets them in a match.
/// </summary>
TEST_CASE("Building settings: a building that can be captured has salvage, in a solo mission alone")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    {
        OpenMap open("building-salvage-solo", Raid);
        const BuildingSettingsEdit store(open.Map(), open.Get("store"));
        CHECK(store.hasSalvage());
        CHECK_EQ(std::string(salvageText(store.salvage).GetString()), "2 Laser");
        const BuildingSettingsEdit bunker(open.Map(), open.Get("bunker"));
        CHECK(bunker.hasSalvage());
        CHECK_EQ(std::string(salvageText(bunker.salvage).GetString()), "None");
        CHECK(!BuildingSettingsEdit(open.Map(), open.Get("gun")).hasSalvage());
        CHECK(!BuildingSettingsEdit::isFor(open.Map(), open.Get("first")));
    }

    OpenMap match("building-salvage-match");
    const EditorObject& control = match.Get("guns");
    CHECK(objectLibrary->isCapturable(control.id));
    CHECK(!BuildingSettingsEdit(match.Map(), match.Get("guns")).hasSalvage());
}

/// <summary>
/// A building's salvage is one step to undo with its other settings. One the script leaves alone is the script's with
/// salvage, which only that gives, and is left alone again without the step; its name alone leaves it so.
/// </summary>
TEST_CASE("Building settings: salvage is one step to undo with the name, and takes a building left alone")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenMap open("building-salvage", Raid);
    EditorObject& bunker = open.Get("bunker");
    REQUIRE(bunker.isLeftAlone);
    const std::string before = open.Text();
    BuildingSettingsEdit named(open.Map(), bunker);
    named.name = "The bunker";
    REQUIRE(named.accept().IsEmpty());
    CHECK(bunker.isLeftAlone);

    BuildingSettingsEdit edit(open.Map(), bunker);
    edit.name = "The store";
    edit.salvage = {{"C ER PPC", 1}, {"Laser", 3}};
    REQUIRE(edit.accept().IsEmpty());
    CHECK(!bunker.isLeftAlone);
    const std::string after = open.Text();
    CHECK(after.contains(R"("salvage": { "C ER PPC": 1, "Laser": 3 })"));
    CHECK(!after.contains("left alone"));

    undoList->undo();
    CHECK(bunker.isLeftAlone);
    CHECK(bunker.salvage.empty());
    CHECK_EQ(bunker.label, "The bunker");
    undoList->redo();
    CHECK_EQ(open.Text(), after);
    undoList->undo();
    undoList->undo();
    CHECK_EQ(open.Text(), before);
    CHECK(!undoList->canUndo());

    // With none again, it isn't what the script does with it that changes.
    EditorObject& store = open.Get("store");
    store.isLeftAlone = true;
    BuildingSettingsEdit none(open.Map(), store);
    none.salvage.clear();
    REQUIRE(none.accept().IsEmpty());
    CHECK(store.salvage.empty());
    CHECK(store.isLeftAlone);
}

/// <summary>
/// The box of a building's salvage: parts are added from the search, their numbers typed, 255 at most, and removed; the
/// settings' Cancel keeps none of it, and what it's saved as is the settings' own.
/// </summary>
TEST_CASE_ISOLATED("Building settings: the salvage set in the window is saved")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const std::string add = "click #salvage-box\n"
                            "expect text #title Salvage - Farmhouse\n"
                            "expect text #given Laser\n"
                            "type c er ppc\n"
                            "key Enter\n"
                            "click #number\n"
                            "key Cmd+A\n"
                            "type 300\n"
                            "expect value #number 255\n"
                            "click \"OK\"\n"
                            "expect text #salvage 2 Laser, 255 C ER PPC\n";
    const MCMissionSource byWindow =
        SavedBy("building-salvage-window", Raid,
                std::format("click cell {0},{1} double\n"
                            "expect text #salvage 2 Laser\n"
                            "{4}"
                            "key Esc\n"
                            "expect menu off Edit > Undo\n"
                            "click cell {0},{1} double\n"
                            "{4}"
                            // The laser goes, and Cancel in the box of the parts keeps those before.
                            "click #salvage-box\n"
                            "click line #given Laser\n"
                            "click \"Remove\"\n"
                            "click \"OK\"\n"
                            "expect text #salvage 255 C ER PPC\n"
                            "click #salvage-box\n"
                            "click line #given C ER PPC\n"
                            "key Del\n"
                            "click \"Cancel\"\n"
                            "expect text #salvage 255 C ER PPC\n"
                            "click \"OK\"\n"
                            // A turret can't be captured.
                            "click cell {2},{3} right\n"
                            "click \"Building Settings\"\n"
                            "expect class #salvage-box off\n"
                            "key Esc\n",
                            Store.x, Store.y, Gun.x, Gun.y, add));

    OpenMap open("building-salvage-own", Raid);
    BuildingSettingsEdit store(open.Map(), open.Get("store"));
    store.salvage = {{"C ER PPC", 255}};
    REQUIRE(store.accept().IsEmpty());
    CHECK_EQ(MCMissionText(byWindow), open.Text());
}

#endif
