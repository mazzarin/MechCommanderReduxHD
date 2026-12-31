// Port-only (Redux HD; the workspace's SPEC-mission-events.md): the Events box, and the box of a condition or an action,
// apart from their windows (EventsBoxEdit.h, EventSettingsLayout.h), and in the window of the systems without MFC
// (window/EventBoxes.h). Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "EditorWindowRun.h"

#include "../../MCEditor/EditorMap.h"
#include "../../MCEditor/EditorText.h"
#include "../../MCEditor/EventSettingsLayout.h"
#include "../../MCEditor/EventsBoxEdit.h"
#include "../../MCEditor/MapPickTool.h"
#include "../../MCEditor/UndoList.h"
#include "mission/MCMissionSource.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace
{
    using namespace MCEditorWindowRun;

    /// <summary>A mission near the middle, where the view starts, with <paramref name="events"/>.</summary>
    std::string MissionWith(std::string_view events)
    {
        constexpr std::string_view Before = R"({
  "format": 1,
  "kind": "match",
  "title": "Mine",
  "description": "The plant.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [180, 180] },
    "depot": { "type": "Processing Plant", "at": [160, 200] }
  },
  "units": {
    "car": { "type": "Sedan", "at": [192, 180], "side": "team 2", "orders": { "do": "none" } },
    "truck": { "type": "Sedan", "at": [192, 186], "side": "team 2", "orders": { "do": "none" } }
  },
)";
        constexpr std::string_view After = R"(  "objectives": {
    "team 1": [
      { "do": "destroy buildings", "targets": ["plant"] },
      { "do": "decided by events", "description": "Hold on", "primary": false }
    ],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
        return std::string(Before).append(events).append(After);
    }

    /// <summary>Three events, of which the second waits for the first.</summary>
    constexpr std::string_view ThreeEvents = R"(  "events": {
    "falls": {
      "when": [{ "destroyed": "plant" }, { "time": "1:00" }],
      "do": [{ "alarm": "on" }, { "wait": "0:05" }, { "alarm": "off" }]
    },
    "follows": { "when": { "after": "falls" }, "do": { "alarm": "on" } },
    "last": { "when": { "time": "2:00" }, "do": { "objective": 2, "of": "team 1", "is": "done" } }
  },
)";

    /// <summary>A map with a text's mission on it, in a game of its own.</summary>
    struct OpenEvents
    {
        explicit OpenEvents(const char* name, std::string_view events = ThreeEvents) : Game(name)
        {
            const MCMissionReading reading = MCReadMission(MissionWith(events));
            REQUIRE_EQ(MCEditorPlay::LinesOf(reading.Mistakes), "");
            MCEditorPlay::MakeMap(Document, reading.Mission);
            putMission(*Document.map, reading.Mission);
        }

        EditorMap& Map() { return *Document.map; }

        MCEditorTestGame Game;
        MapDocument Document;
    };

    std::string Text(const CString& text)
    {
        return text.GetString();
    }

    std::string_view SignOf(FindingTone tone)
    {
        return tone == FindingTone::Mistake ? "x " : tone == FindingTone::Warning ? "! " : "";
    }

    /// <summary>The first text of each line, after its sign, the one at <paramref name="picked"/> after a star.</summary>
    std::string Listed(const std::vector<EventListLine>& lines, const std::optional<size_t>& picked)
    {
        std::string all;

        for (size_t line = 0; line < lines.size(); line++)
        {
            all += std::format("{}{}{};", line == picked ? "*" : "", SignOf(lines[line].sign),
                               Text(lines[line].texts.front()));
        }

        return all;
    }

    std::string EventsOf(const EventsBoxEdit& box)
    {
        return Listed(box.events(), box.event());
    }

    std::string LinesOf(const EventsBoxEdit& box, EventList list)
    {
        const std::optional<EventLine>& at = box.line();
        return Listed(box.lines(list), at.has_value() && at->list == list ? std::optional(at->line) : std::nullopt);
    }

    std::string Said(const EventRemark& remark)
    {
        return std::format("{}{}", SignOf(remark.tone), Text(remark.text));
    }

    /// <summary>A new line of <paramref name="list"/>, of the kind called <paramref name="kind"/>.</summary>
    EventPartEdit NewPart(const EventsBoxEdit& box, EventList list, std::string_view kind)
    {
        std::optional<EventPartEdit> part = box.editLine(list, std::nullopt);
        REQUIRE(part.has_value());
        const std::vector<std::string_view> kinds = part->kinds();
        const auto found = std::ranges::find(kinds, kind);
        REQUIRE(found != kinds.end());
        part->setKind(static_cast<size_t>(found - kinds.begin()));
        return *std::move(part);
    }

    size_t IndexOf(const std::vector<EventSetting>& settings, EventSettingId id)
    {
        const auto found = std::ranges::find(settings, id, &EventSetting::id);
        REQUIRE(found != settings.end());
        return static_cast<size_t>(found - settings.begin());
    }

    constexpr std::array<EventList, 3> Lists = {EventList::When, EventList::OnlyIf, EventList::Do};
}

/// <summary>A change to the events picks what it leaves in place, and keeps the line picked where the event has one.</summary>
TEST_CASE("Events box: what a change to the events leaves is picked")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenEvents open("event-box-events");
    EventsBoxEdit box(open.Map());
    CHECK_EQ(EventsOf(box), "*falls;follows;last;");
    CHECK(!box.line().has_value());
    CHECK(!box.canMoveEvent(-1));
    CHECK(box.canMoveEvent(1));

    box.pickLine(EventLine{EventList::Do, 2});
    CHECK_EQ(LinesOf(box, EventList::Do), "Sound the alarm;Wait 5 seconds;*Stop the alarm;");
    box.copy();
    CHECK_EQ(EventsOf(box), "falls;*falls 2;follows;last;");
    CHECK_EQ(LinesOf(box, EventList::Do), "Sound the alarm;Wait 5 seconds;*Stop the alarm;");
    box.moveEvent(1);
    CHECK_EQ(EventsOf(box), "falls;follows;*falls 2;last;");

    // The one after it takes its place: it has no third thing to do, so no line is picked.
    box.remove();
    CHECK_EQ(EventsOf(box), "falls;follows;*last;");
    CHECK(!box.line().has_value());
    CHECK(!box.canMoveEvent(1));
    box.remove();
    CHECK_EQ(EventsOf(box), "falls;*follows;");

    // Another event has lines of its own.
    box.pickLine(EventLine{EventList::When, 0});
    box.pickEvent(0);
    CHECK(!box.line().has_value());

    // A new one comes after the one picked, with nothing in it yet.
    box.add();
    CHECK_EQ(EventsOf(box), "falls;*x event 3;follows;");
    CHECK_EQ(Text(box.name()), "event 3");
    CHECK_EQ(Text(box.emptyText(EventList::When)), "Nothing yet");
    CHECK_EQ(Text(box.emptyText(EventList::OnlyIf)), "Always");
    CHECK(!box.canAccept());

    box.pickEvent(0);
    box.remove();
    box.remove();
    box.remove();
    CHECK(!box.event().has_value());
    CHECK(!box.canCopy());
    CHECK(!box.canMoveEvent(1));
    CHECK(!box.canRename());
    CHECK(!box.canAddLine(EventList::When));
    CHECK(!box.editLine(EventList::When, std::nullopt).has_value());
    CHECK_EQ(Text(box.name()), "");
    CHECK_EQ(Text(box.emptyText(EventList::When)), "");
    CHECK(box.canAdd());
}

/// <summary>A line moves, goes and comes in its list, and the one that is there then is picked.</summary>
TEST_CASE("Events box: what a change to an event's lines leaves is picked")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenEvents open("event-box-lines");
    EventsBoxEdit box(open.Map());
    CHECK(!box.canEditLine());
    CHECK(!box.canMoveLine(1));

    box.pickLine(EventLine{EventList::Do, 0});
    CHECK(box.canEditLine());
    CHECK(!box.canMoveLine(-1));
    box.moveLine(1);
    CHECK_EQ(LinesOf(box, EventList::Do), "Wait 5 seconds;*Sound the alarm;Stop the alarm;");
    CHECK(box.canMoveLine(-1));
    CHECK(box.canMoveLine(1));
    box.removeLine();
    CHECK_EQ(LinesOf(box, EventList::Do), "Wait 5 seconds;*Stop the alarm;");
    box.removeLine();
    CHECK_EQ(LinesOf(box, EventList::Do), "*Wait 5 seconds;");
    box.removeLine();
    CHECK(!box.line().has_value());
    CHECK_EQ(LinesOf(box, EventList::Do), "");

    // Its box is done: with a line, a new one or another in its place, or without.
    const EventPart clock = NewPart(box, EventList::When, "The mission has run for a time").part();
    box.endLine(EventList::When, std::nullopt, clock);
    CHECK_EQ(LinesOf(box, EventList::When),
             "The plant is destroyed;The mission has run for 1:00;*The mission has run for 5:00;");
    box.endLine(EventList::When, 0, clock);
    CHECK_EQ(LinesOf(box, EventList::When),
             "*The mission has run for 5:00;The mission has run for 1:00;The mission has run for 5:00;");
    box.endLine(EventList::When, 1, std::nullopt);
    CHECK_EQ(box.line(), std::optional(EventLine{EventList::When, 1}));
    box.endLine(EventList::When, std::nullopt, std::nullopt);
    CHECK(!box.line().has_value());
}

/// <summary>
/// The event has the name typed once the keys leave it, and what waits for the event follows it there. One it can't have is
/// said at once, and gives way to the one it has; but the box can't be left with it.
/// </summary>
TEST_CASE("Events box: a name typed is the event's once it's left")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenEvents open("event-box-names");
    EditorMap& map = open.Map();
    EventsBoxEdit box(map);
    box.typeName("last");
    CHECK_EQ(Said(box.remark()), "x Another event has this name.");
    CHECK_EQ(EventsOf(box), "*falls;follows;last;");
    CHECK(!box.canAccept());
    CHECK(!box.takeName());
    CHECK(!box.canAccept());
    CHECK(box.leaveName());
    CHECK_EQ(Text(box.name()), "falls");
    CHECK_EQ(Said(box.remark()), "");
    CHECK(box.canAccept());

    box.typeName("the plant f\xe4llt");
    CHECK_EQ(EventsOf(box), "*falls;follows;last;");
    CHECK(!box.isChanged());
    CHECK(box.canAccept());
    CHECK(box.takeName());
    CHECK_EQ(EventsOf(box), "*the plant f\xe4llt;follows;last;");
    CHECK(!box.leaveName());
    box.pickEvent(1);
    CHECK_EQ(LinesOf(box, EventList::When), "\"the plant f\xe4llt\" has happened;");

    // The name it has, typed again, is no other; and what was typed goes with the event it was typed for.
    box.typeName("follow");
    box.typeName("follows");
    CHECK(!box.leaveName());
    box.typeName("");
    CHECK_EQ(Said(box.remark()), "x Give the event a name.");
    box.pickEvent(2);
    CHECK(!box.leaveName());
    CHECK_EQ(Text(box.name()), "last");
    CHECK(box.canAccept());
    CHECK(box.put());
    CHECK_EQ(map.events.front().Name, "the plant f\u00e4llt");
    CHECK_EQ(map.events[1].Name, "follows");

    // A name with a letter that Windows' text hasn't isn't typed over.
    map.events[1].Name = "\u0141";
    EventsBoxEdit other(map);
    CHECK(other.canRename());
    other.pickEvent(1);
    CHECK(!other.canRename());
}

/// <summary>
/// The box says what is wrong with the name typed, before the line picked, before its event, before another: first what
/// keeps the box from being left. Lists have a sign at each line.
/// </summary>
TEST_CASE("Events box: it says what's wrong with what is picked first")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenEvents open("event-box-remarks");
    EditorMap& map = open.Map();
    // The mission has no time limit, orders are the text's alone, and no event decides the objective that waits for one.
    map.events[0].When.push_back({.Ask = MCEventAsk::TimeLeft, .Seconds = 60});
    map.events[0].Do.push_back({.Act = MCEventAct::Wake, .Units = {"car"}});
    map.events[2].Do = {{.Act = MCEventAct::Alarm},
                        {.Act = MCEventAct::Orders, .Units = {"car"}, .Orders = {{.Do = MCUnitOrder::Sentry}}}};
    map.events.push_back({.Name = "empty"});
    EventsBoxEdit box(map);
    CHECK_EQ(EventsOf(box), "*x falls;follows;last;x empty;");
    CHECK_EQ(LinesOf(box, EventList::When),
             "The plant is destroyed;The mission has run for 1:00;x The time left is 1:00 or less;");
    CHECK_EQ(Said(box.remark()), "x The mission has no time limit.");
    box.pickLine(EventLine{EventList::Do, 3});
    CHECK_EQ(Said(box.remark()), "x Car isn't asleep: choose Asleep until woken in its settings.");
    box.pickLine(EventLine{EventList::Do, 0});
    CHECK_EQ(Said(box.remark()), "x The mission has no time limit.");
    box.typeName("last");
    CHECK_EQ(Said(box.remark()), "x Another event has this name.");

    // A line the box can't change is no mistake.
    box.pickEvent(2);
    box.pickLine(EventLine{EventList::Do, 1});
    CHECK(!box.canEditLine());
    CHECK(!box.editLine(EventList::Do, 1).has_value());
    CHECK_EQ(Said(box.remark()), "Edit it in the mission's text.");
    box.pickLine(EventLine{EventList::When, 0});
    CHECK_EQ(Said(box.remark()), "x \"empty\": it needs something that sets it off.");
    CHECK(!box.canAccept());

    box.pickEvent(3);
    box.remove();
    CHECK_EQ(EventsOf(box), "x falls;follows;*last;");
    CHECK_EQ(Said(box.remark()), "x \"falls\": the mission has no time limit.");
    // A mistake a text can have doesn't keep the box open: the save says it.
    CHECK(box.canAccept());

    box.pickEvent(0);
    box.pickLine(EventLine{EventList::When, 2});
    box.removeLine();
    box.pickLine(EventLine{EventList::Do, 3});
    box.removeLine();
    CHECK_EQ(EventsOf(box), "*falls;follows;last;");
    CHECK_EQ(Said(box.remark()), "! No event decides objective 2 of team 1.");
}

TEST_CASE("Events box: the map has the events of the box in one step to undo")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenEvents open("event-box-put");
    EditorMap& map = open.Map();
    const std::vector<MCMissionEvent> before = map.events;
    EventsBoxEdit box(map);
    undoList->reset();
    CHECK(!box.put());
    CHECK(!undoList->canUndo());

    CHECK_EQ(box.times(), static_cast<int32_t>(EventTimes::Once));
    box.setTimes(static_cast<int32_t>(EventTimes::EachTime));
    CHECK_EQ(box.times(), static_cast<int32_t>(EventTimes::EachTime));
    box.pickEvent(2);
    box.moveEvent(-1);
    CHECK(box.isChanged());
    CHECK(map.events == before);
    CHECK(box.put());
    REQUIRE_EQ(map.events.size(), before.size());
    CHECK(map.events.front().Again);
    CHECK_EQ(map.events[1].Name, "last");
    REQUIRE(undoList->undoName() != nullptr);
    CHECK_EQ(*undoList->undoName(), "Events");
    CHECK(undoList->undo());
    CHECK(map.events == before);
    CHECK(!undoList->canUndo());
}

/// <summary>What the map is asked for goes with the setting, and what was picked there is the setting's.</summary>
TEST_CASE("Events box: a setting is picked on the map as its kind needs")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenEvents open("event-box-picks");
    EditorMap& map = open.Map();
    const EventsBoxEdit box(map);
    constexpr int32_t BuildingOrWall = PICK_STRUCTURE | (PICK_DESTROYABLE | PICK_WALLS) << PICK_FILTER_SHIFT;
    constexpr int32_t Capturable = PICK_STRUCTURE | PICK_CAPTURABLE << PICK_FILTER_SHIFT;
    constexpr int32_t TheseUnits = 3;
    constexpr POINT Plant = {180, 180};
    constexpr POINT Car = {192, 180};
    constexpr MCMapCell Free = {186, 189};

    EventPartEdit destroyed = NewPart(box, EventList::When, "Buildings are destroyed");
    CHECK_EQ(eventPickMode(destroyed, EventSettingId::Things), BuildingOrWall);
    CHECK_EQ(Said(eventPartRemark(destroyed, std::nullopt)), "x Tick a building.");
    setEventPick(destroyed, EventSettingId::Things, map, Plant);
    CHECK_EQ(Said(eventPartRemark(destroyed, std::nullopt)), "The plant is destroyed.");
    // A click on nothing is said, and what was picked before stays.
    setEventPick(destroyed, EventSettingId::Things, map, Car);
    CHECK_EQ(Said(eventPartRemark(destroyed, std::nullopt)), "x No building stands there.");

    const EventPartEdit damaged = NewPart(box, EventList::When, "A building is damaged");
    CHECK_EQ(eventPickMode(damaged, EventSettingId::Place), BuildingOrWall);
    const EventPartEdit captured = NewPart(box, EventList::When, "A building is captured");
    CHECK_EQ(eventPickMode(captured, EventSettingId::Place), Capturable);

    // A place is picked in the world, and is a cell.
    EventPartEdit nearBy = NewPart(box, EventList::When, "Units are near a place");
    CHECK_EQ(eventPickMode(nearBy, EventSettingId::Place), PICK_LOCATION);
    int32_t x = 0;
    int32_t y = 0;
    map.cellToWorld(Free.Col, Free.Row, &x, &y);
    setEventPick(nearBy, EventSettingId::Place, map, {x, y});
    CHECK_EQ(Said(eventPartRemark(nearBy, std::nullopt)),
             "One of team 1's units is within 100 m of the place at [186, 189].");

    EventPartEdit marker = NewPart(box, EventList::Do, "Move an objective's marker");
    CHECK_EQ(eventPickMode(marker, EventSettingId::MarkerCell), PICK_LOCATION);
    setEventPick(marker, EventSettingId::MarkerCell, map, {x, y});
    CHECK_EQ(std::get<MCEventAction>(marker.part()).At, std::optional(Free));

    EventPartEdit left = NewPart(box, EventList::When, "Few units are left");
    left.setValue(EventSettingId::Force, TheseUnits);
    CHECK_EQ(eventPickMode(left, EventSettingId::Units), PICK_UNIT);
    setEventPick(left, EventSettingId::Units, map, Car);
    CHECK_EQ(std::get<MCEventCondition>(left.part()).Units, std::vector<std::string>{"car"});
}

/// <summary>
/// One of "any of these" with others in it is changed in a box of its own, and so on for a few boxes, one over the other. One
/// deeper in is changed in the text alone: the box says so as it's picked.
/// </summary>
TEST_CASE("Events box: a list deep in \"any of these\" is the text's to change")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    OpenEvents open("event-box-among");
    EditorMap& map = open.Map();
    const MCEventCondition time{.Ask = MCEventAsk::Time, .Seconds = 60};
    constexpr size_t Boxes = 4;
    MCEventCondition inner{.Ask = MCEventAsk::AnyOf, .Among = {time, time}};
    map.events[0].When = {{.Ask = MCEventAsk::AnyOf, .Among = {inner, time}}};

    for (size_t i = 0; i < Boxes; i++)
    {
        inner = {.Ask = MCEventAsk::AnyOf, .Among = {inner}};
    }

    map.events[1].When = {inner};
    const EventsBoxEdit box(map);
    const std::optional<EventPartEdit> any = box.editLine(EventList::When, 0);
    REQUIRE(any.has_value());
    CHECK(any->canEditAmong(0));
    EventsBoxEdit other(map);
    other.pickEvent(1);
    std::optional<EventPartEdit> deep = other.editLine(EventList::When, 0);
    REQUIRE(deep.has_value());

    for (size_t i = 1; i < Boxes; i++)
    {
        CHECK(deep->canEditAmong(0));
        deep.emplace(deep->editAmong(0));
    }

    CHECK(!deep->canEditAmong(0));
    CHECK_EQ(Said(eventPartRemark(*deep, 0)), "Edit it in the mission's text.");
    const std::string all = "Any of these: (any of these: the mission has run for 1:00; the mission has run for 1:00); "
                            "the mission has run for 1:00.";
    CHECK_EQ(Said(eventPartRemark(*any, 0)), all);
    CHECK_EQ(Said(eventPartRemark(*any, 1)), all);
    CHECK_EQ(Said(eventPartRemark(*any, std::nullopt)), all);
    CHECK_EQ(Said(eventPartRemark(NewPart(box, EventList::When, "Any of these"), std::nullopt)), "x Add a condition.");
}

/// <summary>
/// The settings of every kind, with choices that have room and that haven't, are in the box and beside each other, the lists
/// last.
/// </summary>
TEST_CASE("Events box: no setting is over another")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    using namespace EventSettings;
    OpenEvents open("event-box-layout");
    const EventsBoxEdit box(open.Map());
    std::string wrong;

    for (const EventList list : Lists)
    {
        std::optional<EventPartEdit> part = box.editLine(list, std::nullopt);
        REQUIRE(part.has_value());

        for (size_t kind = 0; kind < part->kinds().size(); kind++)
        {
            part->setKind(kind);
            const std::vector<EventSetting> settings = part->settings();

            for (const bool isRoomy : {true, false})
            {
                const Layout layout =
                    layoutOf(settings, [isRoomy](const std::vector<std::string>&, int) { return isRoomy; });
                REQUIRE_EQ(layout.places.size(), settings.size());

                for (size_t i = 0; i < settings.size(); i++)
                {
                    const EventSettingPlace& one = layout.places[i];
                    // A cell's row stands beside its column.
                    const int width = settings[i].kind == EventSettingKind::Cell ? COLUMN_WIDTH : one.width;
                    const int right = one.left + (std::max)(width, one.captionWidth);
                    bool isRight = right <= widthOf(COLUMNS) && one.top < layout.height;

                    for (size_t j = 0; j < settings.size(); j++)
                    {
                        const EventSettingPlace& other = layout.places[j];
                        isRight &= j == i || other.top != one.top || other.left >= right || other.left < one.left;
                        isRight &= isList(settings[j]) || !isList(settings[i]) || other.top < one.top;
                        isRight &=
                            !other.button.has_value() || other.top != one.top || *other.button >= one.left + width;
                    }

                    wrong += isRight ? "" : std::format("{}: {}\n", part->kinds()[kind], settings[i].caption);
                }
            }
        }
    }

    CHECK_EQ(wrong, "");

    // A place on the map has its cell between its name and the button.
    EventPartEdit nearBy = NewPart(box, EventList::When, "Units are near a place");
    nearBy.setCell(EventSettingId::PlaceCell, 186, 189);
    const std::vector<EventSetting> settings = nearBy.settings();
    const auto hasRoom = [](const std::vector<std::string>&, int width) { return width > COLUMN_WIDTH; };
    const Layout layout = layoutOf(settings, hasRoom);
    const EventSettingPlace& place = layout.places[IndexOf(settings, EventSettingId::Place)];
    const EventSettingPlace& cell = layout.places[IndexOf(settings, EventSettingId::PlaceCell)];
    CHECK_EQ(place.width, widthOf(2));
    CHECK_EQ(place.button, std::optional(3 * COLUMN_STEP));
    CHECK_EQ(cell.left, 2 * COLUMN_STEP);
    CHECK_EQ(cell.top, place.top);
    CHECK_EQ(cell.width, CELL_WIDTH);
    CHECK(!cell.button.has_value());
    // Choices take the columns they need.
    CHECK_EQ(layout.places[IndexOf(settings, EventSettingId::Force)].width, widthOf(2));
}

/// <summary>The box makes its fields again for another setting or other choices, not for another value.</summary>
TEST_CASE("Events box: a setting keeps its field while its value changes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    using namespace EventSettings;
    OpenEvents open("event-box-shapes");
    const EventsBoxEdit box(open.Map());
    constexpr int32_t TheseUnits = 3;
    EventPartEdit nearBy = NewPart(box, EventList::When, "Units are near a place");
    const std::vector<EventSetting> before = shapesOf(nearBy.settings());
    nearBy.setValue(EventSettingId::Within, 60);
    nearBy.setValue(EventSettingId::Force, 1);
    CHECK(shapesOf(nearBy.settings()) == before);
    nearBy.setValue(EventSettingId::Force, TheseUnits);
    const std::vector<EventSetting> named = shapesOf(nearBy.settings());
    CHECK(named != before);
    nearBy.setTicked(EventSettingId::Units, 0, true);
    CHECK(shapesOf(nearBy.settings()) == named);

    constexpr int32_t OutOfRange = 70000;
    CHECK_EQ(Text(numberText(0)), "0");
    CHECK_EQ(Text(numberText(OutOfRange)), "70000");
    CHECK_EQ(Text(numberText(-1)), "");
    CHECK_EQ(Text(numberText(std::nullopt)), "");
}

/// <summary>
/// Events made in the window, by the keys, the pointer and picks on the map, give the files of a mission's text that says
/// the same; their one step is undone and done again.
/// </summary>
TEST_CASE_ISOLATED("Events box: events made in the window are saved as the text's own")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    CheckSavedAs(MissionWith({}),
                 "menu Mission > Events...\n"
                 "expect text #events This mission has no events yet.\n"
                 "expect class #copy off\n"
                 "expect class #when-add off\n"
                 // Adding is the first thing to do, and then naming.
                 "key Enter\n"
                 "expect value #name-box event 1\n"
                 "expect class #ok off\n"
                 "expect text #finding It needs something that sets it off.\n"
                 "key Cmd+A\n"
                 "type the plant falls\n"
                 "key Enter\n"
                 "expect text #events the plant falls\n"
                 // The keys are now in When: Enter adds its first line.
                 "key Enter\n"
                 "expect text #title When\n"
                 "choose #kind-box Buildings are destroyed\n"
                 "expect text #finding Tick a building.\n"
                 "expect class #ok off\n"
                 "click #setting-0-pick\n"
                 "expect status Click a b\n"
                 "expect menu off Mission > Events...\n"
                 "click cell 180,180\n"
                 "expect text #finding The plant is destroyed.\n"
                 "click #ok\n"
                 "expect text #when The plant is destroyed\n"
                 "expect text #finding It needs something to do.\n"
                 "click #only-if-add\n"
                 "expect text #title Only If\n"
                 "choose #kind-box The mission has run for a time\n"
                 "click #not-box\n"
                 "click #setting-0-box\n"
                 "key Cmd+A\n"
                 "type 1:30\n"
                 "key Enter\n"
                 "click #do-add\n"
                 "choose #kind-box Show a message\n"
                 "expect text #finding Type the message.\n"
                 "click #setting-0-box\n"
                 "type Down.\n"
                 "choose #setting-1-box Team 1\n"
                 "click #ok\n"
                 "click #do-add\n"
                 "choose #kind-box Sound or stop the alarm\n"
                 "key Enter\n"
                 "click #do-add\n"
                 "choose #kind-box Wait\n"
                 "click #setting-0-box\n"
                 "key Cmd+A\n"
                 "type 0:05\n"
                 "key Enter\n"
                 "expect class #line-down off\n"
                 "click #line-up\n"
                 "click #add\n"
                 "expect value #name-box event 2\n"
                 "key Cmd+A\n"
                 "type they come\n"
                 "key Enter\n"
                 "choose #times-box Happens each time\n"
                 "expect text #events they come\n"
                 "click #when-add\n"
                 "choose #kind-box Any of these\n"
                 "expect text #finding Add a condition.\n"
                 "expect class #setting-0-among-edit off\n"
                 "click #setting-0-among-add\n"
                 "expect text #title Any of These\n"
                 "choose #kind-box Units are near a place\n"
                 "click #setting-0-pick\n"
                 "click cell 186,189\n"
                 "expect value #setting-1-box 186\n"
                 "expect value #setting-1-row-box 189\n"
                 "click #setting-2-box\n"
                 "key Cmd+A\n"
                 "type 60\n"
                 "choose #setting-3-box Team 2\n"
                 "click #ok\n"
                 "expect text #setting-0-list within 60 m of the place at [186, 189]\n"
                 "click #setting-0-among-add\n"
                 "choose #kind-box The mission has run for a time\n"
                 "key Enter\n"
                 "expect text #setting-0-list The mission has run for 5:00\n"
                 "click #ok\n"
                 "click #do-add\n"
                 "choose #kind-box Decide an objective\n"
                 "choose #setting-0-box Objective 2 of team 1 (Hold on)\n"
                 "key Enter\n"
                 "click #do-add\n"
                 "choose #kind-box Damage buildings\n"
                 "click line #setting-0-list plant\n"
                 "expect text #finding Tick a building.\n"
                 "key Space\n"
                 "click #setting-1-box\n"
                 "key Cmd+A\n"
                 "type 40\n"
                 "expect text #finding Make the plant 40 % damaged.\n"
                 "key Enter\n"
                 "click #ok\n"
                 "expect menu on Edit > Undo\n"
                 "key Cmd+Z\n"
                 "menu Mission > Events...\n"
                 "expect text #events This mission has no events yet.\n"
                 "key Esc\n"
                 "menu Edit > Redo\n",
                 MissionWith(R"(  "events": {
    "the plant falls": {
      "when": { "destroyed": "plant" },
      "only if": { "not": { "time": "1:30" } },
      "do": [{ "say": "Down.", "to": "team 1" }, { "wait": "0:05" }, { "alarm": "on" }]
    },
    "they come": {
      "when": { "any of": [{ "near": [186, 189], "within": 60, "who": "team 2" }, { "time": "5:00" }] },
      "again": true,
      "do": [{ "objective": 2, "of": "team 1", "is": "done" }, { "damage": "plant", "to": 40 }]
    }
  },
)"));
}

/// <summary>A train is chosen by its number and its speed typed, in a mission that has trains.</summary>
TEST_CASE_ISOLATED("Events box: a train's speed set in the window is saved as the text's own")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const auto missionWith = [](std::string_view events)
    {
        constexpr std::string_view Before = R"({
  "format": 1,
  "kind": "solo",
  "title": "Mine",
  "drop zones": [[176, 66]],
  "units": { "car": { "type": "Sedan", "at": [192, 180], "side": "enemy", "orders": { "do": "none" } } },
)";
        constexpr std::string_view After = R"(  "objectives": [{ "do": "destroy all enemies" }],
  "train cars": [
    { "file": "engine", "x": -640, "y": 1280, "rotation": 45 },
    { "file": "engine", "train": 2, "x": 640, "y": 1280, "rotation": 45 }
  ]
}
)";
        return std::string(Before).append(events).append(After);
    };

    CheckSavedAs(missionWith({}),
                 "menu Mission > Events...\n"
                 "key Enter\n"
                 "click #when-add\n"
                 "choose #kind-box The mission has run for a time\n"
                 "key Enter\n"
                 "click #do-add\n"
                 "choose #kind-box Set a train's speed\n"
                 "expect text #finding Run train 1 at 8 m/s.\n"
                 "choose #setting-0-box Train 2\n"
                 "click #setting-1-box\n"
                 "key Cmd+A\n"
                 "type 46\n"
                 "expect text #finding Speed: type a number from 0 to 45.\n"
                 "expect class #ok off\n"
                 "key Cmd+A\n"
                 "type 12\n"
                 "expect text #finding Run train 2 at 12 m/s.\n"
                 "click #ok\n"
                 "expect text #do Run train 2 at 12 m/s\n"
                 "click #ok\n",
                 missionWith(R"(  "events": {
    "event 1": { "when": { "time": "5:00" }, "do": { "train speed": 12, "train": 2 } }
  },
)"));
}

/// <summary>
/// The keys go through the box as in Windows': Enter does what a double click does, Delete takes out what's picked, a name
/// it can't have gives way, and a box with changes asks before it goes.
/// </summary>
TEST_CASE_ISOLATED("Events box: the keys pick, open and take out, and a changed box asks before it closes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("event-box-keys");
    MakeOwnMap(game, MissionWith(ThreeEvents));
    RunWindow(game,
              std::format("menu File > Open...\n"
                          "type {0}\n"
                          "key Enter\n"
                          "menu Mission > Events...\n"
                          "expect value #name-box falls\n"
                          "expect class #up off\n"
                          "expect class #line-edit off\n"
                          "key Down\n"
                          "expect value #name-box follows\n"
                          "expect text #when has happened\n"
                          "key Enter\n"
                          // A letter the game hasn't doesn't stay.
                          "key Cmd+A\n"
                          "type \u0141ast\n"
                          "expect value #name-box ?ast\n"
                          "key Cmd+A\n"
                          "type last\n"
                          "expect text #finding Another event has this name.\n"
                          "expect class #ok off\n"
                          "key Enter\n"
                          "expect value #name-box follows\n"
                          "key Down\n"
                          "key Enter\n"
                          "expect text #title When\n"
                          "expect value #kind-box 7\n"
                          "key Esc\n"
                          "key Del\n"
                          "expect text #when Nothing yet\n"
                          "expect text #finding It needs something that sets it off.\n"
                          "expect class #ok off\n"
                          "answer no\n"
                          "key Esc\n"
                          "expect message Close without keeping the changes to the events?\n"
                          "expect value #name-box follows\n"
                          "click line #do Sound double\n"
                          "expect text #title Do\n"
                          "choose #setting-0-box Stops\n"
                          "click #cancel\n"
                          "expect text #do Sound the alarm\n"
                          "click line #events falls double\n"
                          "key Cmd+A\n"
                          "type fell\n"
                          "click line #events last\n"
                          "expect text #events fell\n"
                          "expect value #name-box last\n"
                          "key Del\n"
                          "expect value #name-box follows\n"
                          "expect class #down off\n"
                          "answer yes\n"
                          "key Esc\n"
                          "menu Mission > Events...\n"
                          "expect text #events falls\n"
                          "expect text #events last\n"
                          "key Esc\n"
                          "expect menu off Edit > Undo\n",
                          OwnMap),
              "message: Close without keeping the changes to the events?\n"
              "message: Close without keeping the changes to the events?\n");
}

/// <summary>"Any of these" is changed in its box, but for another such list in it; what a kind has stays while it's another.</summary>
TEST_CASE_ISOLATED("Events box: a condition of any of several is changed in a box of its own")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("event-box-any");
    MakeOwnMap(game, MissionWith(R"(  "events": {
    "any": {
      "when": { "any of": [{ "any of": [{ "time": "1:00" }, { "destroyed": "plant" }] }, { "time": "2:00" }, { "time": "3:00" }] },
      "do": { "objective": 2, "of": "team 1", "is": "done" }
    }
  },
)"));
    RunWindow(game, std::format("menu File > Open...\n"
                                "type {0}\n"
                                "key Enter\n"
                                "menu Mission > Events...\n"
                                "click line #when Any of these\n"
                                "click #line-edit\n"
                                "expect text #settings One of these is enough\n"
                                "click line #setting-0-list Any of these: the\n"
                                "expect text #finding Any of these: (any of these\n"
                                "click #setting-0-among-edit\n"
                                "expect text #title Any of These\n"
                                "expect text #settings One of these is enough\n"
                                "key Esc\n"
                                "expect text #title When\n"
                                "click line #setting-0-list Any of these: the\n"
                                "key Down\n"
                                "expect text #finding Any of these: (any of these\n"
                                "key Enter\n"
                                "expect text #title Any of These\n"
                                "expect value #setting-0-box 2:00\n"
                                "click #setting-0-box\n"
                                "key Cmd+A\n"
                                "type 2:3x\n"
                                "expect class #ok off\n"
                                "key Backspace\n"
                                "type 0\n"
                                "click #ok\n"
                                "expect text #setting-0-list The mission has run for 2:30\n"
                                "click line #setting-0-list Any of these: the\n"
                                "key Del\n"
                                "click line #setting-0-list 3:00\n"
                                "click #setting-0-among-remove\n"
                                "expect text #finding Any of these: the mission has run for 2:30.\n"
                                "click #not-box\n"
                                "expect text #settings None of these may be so\n"
                                // Another kind and back: the list is as it was.
                                "choose #kind-box A building is captured\n"
                                "choose #kind-box Any of these\n"
                                "expect text #setting-0-list The mission has run for 2:30\n"
                                "click #setting-0-among-edit\n"
                                "expect text #title When\n"
                                "click #cancel\n"
                                "key Esc\n",
                                OwnMap));
}

/// <summary>A press on what is off does nothing, as on Windows: the name typed stays, and the box with it.</summary>
TEST_CASE_ISOLATED("Events box: a press on OK while it's off keeps the name typed and the box")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("event-box-off");
    MakeOwnMap(game, MissionWith(ThreeEvents));
    RunWindow(game, std::format("menu File > Open...\n"
                                "type {0}\n"
                                "key Enter\n"
                                "menu Mission > Events...\n"
                                "click #name-box\n"
                                "key Cmd+A\n"
                                "type last\n"
                                "expect class #ok off\n"
                                "click #ok\n"
                                "expect class #ok off\n"
                                "expect value #name-box last\n"
                                "expect text #finding Another event has this name.\n"
                                // The keys are still the field's.
                                "type er\n"
                                "expect value #name-box laster\n"
                                "click #ok\n"
                                "menu Mission > Events...\n"
                                "expect text #events laster\n"
                                "key Esc\n",
                                OwnMap));
}

#endif
