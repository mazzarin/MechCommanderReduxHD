// Port-only (Redux HD): how a drop zone's units stand, apart from its box's windows (DropZoneSettingsEdit.h) and in the window
// of the systems without MFC (window/DropZoneBoxes.h). Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/BuildingSettingsEdit.h"
#include "../../MCEditor/DropZoneSettingsEdit.h"
#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorObject.h"
#include "../../MCEditor/MissionFile.h"
#include "../../MCEditor/UndoList.h"
#include "mission/MCDropZone.h"
#include "mission/MCMissionSource.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <string>
#include <vector>

namespace
{
    using namespace MCEditorWindowRun;

    /// <summary>A match map with team 1's drop zones near the middle, where the view starts.</summary>
    constexpr std::string_view Mission = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The drop zones.",
  "drop zones": {
    "team 1": [[170, 174], { "at": [180, 174], "facing": "east" }, [176, 186]],
    "team 2": [[170, 290], [176, 290], [182, 290]]
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    // The ways' places in MCMissionWords::Ways.
    constexpr int32_t South = 0;
    constexpr int32_t East = 2;
    constexpr int32_t North = 4;
    constexpr int32_t Northwest = 5;
    constexpr int32_t West = 6;
    constexpr int32_t Southwest = 7;
    constexpr int32_t Differ = -1;

    /// <summary>How the units of team 1's drop zones stand on <paramref name="map"/>, in the text's order.</summary>
    std::vector<MCDropZoneFormation> TeamOnes(const EditorMap& map)
    {
        constexpr int32_t TeamOne = 2;
        std::vector<MCDropZoneFormation> formations;

        for (const EditorObject* const zone : map.dropZones)
        {
            if (zone->side == TeamOne)
            {
                formations.push_back(zone->formation);
            }
        }

        return formations;
    }

    /// <summary>Selects the first <paramref name="count"/> of the drop zones of <paramref name="map"/> alone.</summary>
    void SelectFirst(EditorMap& map, size_t count)
    {
        for (EditorObject* const zone : map.dropZones)
        {
            zone->selected = count > 0;
            count -= zone->selected ? 1 : 0;
        }
    }
}

/// <summary>
/// The box shows what the drop zones chosen have in common, and gives them what is chosen: a part left blank stays as each
/// has it. It's one step to undo, and none without a change. A drop zone has none of a building's settings.
/// </summary>
TEST_CASE("Drop zone settings: the drop zones chosen get what is chosen, as one step to undo")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OwnGameOpen open("drop-zones", Mission);
    EditorMap& map = open.Map();
    const std::string before = open.Text();
    const std::vector<MCDropZoneFormation> start = {{}, {.Facing = East}, {}};
    REQUIRE((TeamOnes(map) == start));
    CHECK(std::ranges::none_of(map.dropZones,
                               [&map](const EditorObject* zone) { return BuildingSettingsEdit::isFor(map, *zone); }));

    std::string directions;
    std::ranges::for_each(DropZoneSettingsEdit::directions(),
                          [&directions](const CString& name) { directions += std::string(name.GetString()) + ","; });
    CHECK_EQ(directions, "South,Southeast,East,Northeast,North,Northwest,West,Southwest,");

    SelectFirst(map, 1);
    DropZoneSettingsEdit one(map);
    CHECK_EQ(std::string(one.title().GetString()), "Drop Zone Settings");
    CHECK_EQ(one.facing, South);
    CHECK_EQ(one.square, South);
    one.accept();
    CHECK(!undoList->canUndo());

    SelectFirst(map, 2);
    DropZoneSettingsEdit two(map);
    CHECK_EQ(std::string(two.title().GetString()), "Drop Zone Settings - 2 Drop Zones");
    CHECK_EQ(two.facing, Differ);
    CHECK_EQ(two.square, South);
    two.accept();
    CHECK(!undoList->canUndo());

    // Which way they face is left as it is, for each.
    two.square = North;
    two.accept();
    CHECK(
        (TeamOnes(map) == std::vector<MCDropZoneFormation>{{.Square = North}, {.Facing = East, .Square = North}, {}}));
    REQUIRE(undoList->undoName() != nullptr);
    CHECK_EQ(*undoList->undoName(), "Drop Zone Settings");

    DropZoneSettingsEdit again(map);
    again.facing = West;
    again.accept();
    CHECK((TeamOnes(map) ==
           std::vector<MCDropZoneFormation>{{.Facing = West, .Square = North}, {.Facing = West, .Square = North}, {}}));
    const std::string after = open.Text();
    undoList->undo();
    undoList->undo();
    CHECK_EQ(open.Text(), before);
    CHECK(!undoList->canUndo());
    undoList->redo();
    undoList->redo();
    CHECK_EQ(open.Text(), after);
}

/// <summary>
/// The box in the window, from the right-click menu of one drop zone and of two chosen, saves the map as the mission's text
/// would have it.
/// </summary>
TEST_CASE_ISOLATED("Drop zone settings: what is set in the window is saved as the mission's text has it")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCMissionSource saved = SavedBy("drop-zone-window", Mission,
                                          "click cell 170,174 right\n"
                                          "click \"Drop Zone Settings\"\n"
                                          "expect text #caption Drop Zone Settings\n"
                                          "expect value #facing-box 0\n"
                                          "expect text #help One unit starts at the drop zone.\n"
                                          "key Enter\n"
                                          "expect menu off Edit > Undo\n"
                                          // Two, by the menu of the second: the first stays chosen.
                                          "hold Shift\n"
                                          "click cell 180,174\n"
                                          "hold none\n"
                                          "click cell 180,174 right\n"
                                          "click \"Drop Zone Settings\"\n"
                                          "expect text #caption Drop Zone Settings - 2 Drop Zones\n"
                                          "choose #square-box Northwest\n"
                                          "key Enter\n"
                                          "click cell 176,186 right\n"
                                          "click \"Drop Zone Settings\"\n"
                                          "choose #facing-box West\n"
                                          "choose #square-box East\n"
                                          "key Esc\n"
                                          "click cell 176,186 right\n"
                                          "click \"Drop Zone Settings\"\n"
                                          "expect value #square-box 0\n"
                                          "choose #facing-box Southwest\n"
                                          "click \"OK\"\n"
                                          "key Cmd+Z\n"
                                          "expect menu on Edit > Redo\n"
                                          "key Cmd+Y\n");
    const std::vector<MCMissionDropZone> teamOnes = {
        {.At = {170, 174}, .Formation = {.Square = Northwest}},
        {.At = {180, 174}, .Formation = {.Facing = East, .Square = Northwest}},
        {.At = {176, 186}, .Formation = {.Facing = Southwest}}};
    CHECK((saved.DropZones.front() == teamOnes));
}

#endif
