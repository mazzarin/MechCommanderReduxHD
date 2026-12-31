// Port-only (Redux HD; the workspace's SPEC-mission-events.md): what the map editor's Events box changes, and how
// (MCEditor/MissionEventsEdit.h, EventPartEdit.h), on the editor's core without its windows. Built as EditorWriterTests.cpp
// is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "../../MCEditor/EventSettingsLayout.h"
#include "../../MCEditor/MissionEvents.h"
#include "../../MCEditor/MissionEventsEdit.h"

#include "mission/MCEventSentence.h"
#include "mission/MCMissionEventFields.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace
{
    using namespace MCEditorPlay;

    /// <summary>A match with an event of each kind of condition and action, some turned round and in each other.</summary>
    constexpr std::string_view MatchText = R"({
  "format": 1,
  "kind": "match",
  "title": "Events",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "time limit": "20:00",
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [160, 250] },
    "depot": { "type": "Processing Plant", "at": [160, 200] },
    "gate": { "type": "Large Gate", "at": [220, 180] }
  },
  "units": {
    "taker": { "type": "Bulldog", "at": [150, 200], "side": "team 1", "orders": { "do": "none" } },
    "sleeper": { "type": "Bulldog", "at": [100, 165], "side": "team 1", "comes in at": "asleep", "orders": { "do": "none" } },
    "late": { "type": "Bulldog", "at": [100, 185], "side": "team 1", "comes in at": "never", "orders": { "do": "none" } },
    "prey": { "type": "Sedan", "at": [250, 100], "side": "team 2", "orders": { "do": "none" } }
  },
  "events": {
    "asks": {
      "when": [
        { "time": "0:05" }, { "time left": "4:45" }, { "captured": "depot", "by": "team 1" }, { "captured": "depot" },
        { "destroyed": ["plant", "depot"], "at least": 1 }, { "destroyed": "plant" }, { "damaged": "plant", "to": 30 },
        { "near": [230, 118], "within": 60, "who": ["taker", "prey"], "at least": "all" }, { "near": "depot", "who": "team 2" },
        { "units left": "team 2", "at most": 1 }, { "units left": ["prey"] }, { "after": "acts", "seconds": 3 },
        { "objective": 2, "of": "team 1", "is": "failed" }, { "not": { "captured": "depot", "by": "team 2" } },
        { "any of": [{ "time": "50:00" }, { "not": { "units left": ["prey"], "at most": 0 } }] },
        { "fighting": ["taker", "prey"], "at least": "all" }
      ],
      "only if": [{ "chance": 30 }, { "not": { "any of": [{ "any of": [{ "time": "1:00" }, { "chance": 5 }] }, { "after": "acts" }] } }],
      "again": true,
      "do": { "alarm": "on" }
    },
    "acts": {
      "when": { "time": "0:00" },
      "do": [
        { "wake": "sleeper" }, { "bring in": "late" }, { "say": "They \"wake\".", "to": "team 1" }, { "wait": "0:05" },
        { "voice": "two minutes left", "to": "team 2" }, { "alarm": "off" }, { "destroy": ["plant", "depot"] },
        { "damage": "plant", "to": 40 }, { "side": "depot", "is": "third side" }, { "capture": "depot", "is": "refused" },
        { "gate": "gate", "is": "free" }, { "objective": 2, "of": "team 1", "is": "done" },
        { "reveal": [120, 120], "within": 80 }, { "reveal": "plant", "to": "team 1" }, { "marker": 1, "of": "team 1", "at": [180, 180] }
      ]
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies", "description": "Win" }, { "do": "decided by events", "primary": false }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";

    constexpr std::string_view SoloText = R"({
  "format": 1,
  "kind": "solo",
  "title": "Alone",
  "drop zones": [[150, 150]],
  "time limit": "20:00",
  "buildings": { "depot": { "type": "Processing Plant", "at": [160, 200] } },
  "units": { "guard": { "type": "Bulldog", "at": [185, 150], "side": "enemy", "orders": { "do": "none" } } },
  "events": {
    "strikes": {
      "when": { "captured": "depot", "by": "player" },
      "do": [{ "strike": [185, 150], "with": "small artillery" }, { "side": "depot", "is": "allied" }, { "say": "Down." }]
    }
  },
  "objectives": [{ "do": "destroy all enemies" }]
}
)";

    /// <summary>
    /// What a new line of each kind says, by its list (0 When, 1 Only if, 2 Do), and what is wrong with it till more is
    /// chosen.
    /// </summary>
    constexpr std::string_view NewLines = R"(a match
0: Units are near a place | One of team 1's units is within 100 m of the depot
0: A building is damaged | The depot is at least 50 % damaged
0: Buildings are destroyed | No building is destroyed | Tick a building.
0: Few units are left | Units of team 2 left: none
0: A building is captured | The depot is captured
0: The mission has run for a time | The mission has run for 5:00
0: Little time is left | The time left is 2:00 or less
0: Another event has happened | "acts" has happened
0: An objective is done or failed | Objective 1 of team 1 (Win) is done
0: Units are fighting | No unit is fighting | Tick a unit.
0: Any of these | Any of these: none | Add a condition.
1: Units are near a place | One of team 1's units is within 100 m of the depot
1: A building is damaged | The depot is at least 50 % damaged
1: Buildings are destroyed | No building is destroyed | Tick a building.
1: Few units are left | Units of team 2 left: none
1: A building is captured | The depot is captured
1: The mission has run for a time | The mission has run for 5:00
1: Little time is left | The time left is 2:00 or less
1: Another event has happened | "acts" has happened
1: An objective is done or failed | Objective 1 of team 1 (Win) is done
1: Units are fighting | No unit is fighting | Tick a unit.
1: Any of these | Any of these: none | Add a condition.
1: By chance | 50 % of the time
2: Play the computer's voice | The computer's voice to both teams: Objective complete
2: Wake units | Wake the sleeper
2: Show a place on the map | Show both teams the map within 100 m of the depot
2: Move an objective's marker | Move the marker of objective 1 of team 1 (Win) to none | Type a column and a row, or pick the place on the map.
2: Open or close gates | Keep the gate open
2: Bring in units | Bring in the late
2: Damage buildings | Make no building 50 % damaged | Tick a building.
2: Destroy buildings | Destroy no building | Tick a building.
2: Call an artillery strike | Call a large artillery strike on the depot
2: Show a message | Say to both teams:  | Type the message.
2: Wait | Wait 10 seconds
2: Decide an objective | Mark objective 2 of team 1 (decided by events) as done
2: Change a building's side | Give no building to team 1 | Tick a building.
2: Allow or refuse a capture | Allow the capture of no building | Tick a building.
2: Sound or stop the alarm | Sound the alarm
2: Make an earthquake | Make an earthquake of 100 % within 500 m of the depot
a solo mission
0: Units are near a place | One of the player's units is within 100 m of the depot
0: A building is damaged | The depot is at least 50 % damaged
0: Buildings are destroyed | The depot is destroyed
0: Few units are left | Units of the enemy left: none
0: A building is captured | The depot is captured
0: The mission has run for a time | The mission has run for 5:00
0: Little time is left | The time left is 2:00 or less
0: Another event has happened | "strikes" has happened
0: An objective is done or failed | Objective 1 (destroy all enemies) is done
0: Units are fighting | The guard is fighting
0: Any of these | Any of these: none | Add a condition.
0: All of these | All of these: none | Add a condition.
0: Units are lost | All of the enemy's units are destroyed
0: A switch is on or off | The switch "" is on | No event has a switch yet. First add an action that turns on one.
0: A counter has a number | The counter "" is at least 1 | No event has a counter yet. First add an action that changes one.
0: A timer runs out | The timer "" has run out | No event has a timer yet. First add an action that starts one.
0: The alarm was raised | The alarm was raised
0: A gate is open or closed | No building is open | No gate has a name yet. Pick one on the map.
1: Units are near a place | One of the player's units is within 100 m of the depot
1: A building is damaged | The depot is at least 50 % damaged
1: Buildings are destroyed | The depot is destroyed
1: Few units are left | Units of the enemy left: none
1: A building is captured | The depot is captured
1: The mission has run for a time | The mission has run for 5:00
1: Little time is left | The time left is 2:00 or less
1: Another event has happened | "strikes" has happened
1: An objective is done or failed | Objective 1 (destroy all enemies) is done
1: Units are fighting | The guard is fighting
1: Any of these | Any of these: none | Add a condition.
1: By chance | 50 % of the time
1: All of these | All of these: none | Add a condition.
1: Units are lost | All of the enemy's units are destroyed
1: A switch is on or off | The switch "" is on | No event has a switch yet. First add an action that turns on one.
1: A counter has a number | The counter "" is at least 1 | No event has a counter yet. First add an action that changes one.
1: A timer runs out | The timer "" has run out | No event has a timer yet. First add an action that starts one.
1: The alarm was raised | The alarm was raised
1: A gate is open or closed | No building is open | No gate has a name yet. Pick one on the map.
2: Play the computer's voice | The computer's voice: Objective complete
2: Wake units | Wake no unit | No unit is asleep. Choose Asleep until woken in a unit's settings.
2: Show a place on the map | Show the player the map within 100 m of the depot
2: Move an objective's marker | Move the marker of objective 1 (destroy all enemies) to none | Type a column and a row, or pick the place on the map.
2: Open or close gates | Keep no building open | No gate has a name yet. Pick one on the map.
2: Bring in units | Bring in no unit | No unit is out of play. Choose Out of play in a unit's settings.
2: Damage buildings | Make the depot 50 % damaged
2: Destroy buildings | Destroy the depot
2: Call an artillery strike | Call a large artillery strike on the depot
2: Show a message | Say:  | Type the message.
2: Wait | Wait 10 seconds
2: Decide an objective | Mark objective 1 (destroy all enemies) as done
2: Change a building's side | Give the depot to the player and the allies
2: Allow or refuse a capture | Allow the capture of no building | Tick a building or a vehicle.
2: Sound or stop the alarm | Sound the alarm
2: Make an earthquake | Make an earthquake of 100 % within 500 m of the depot
2: Turn a switch on or off | Turn the switch "" on | Type a name for the switch.
2: Change a counter | Add 1 to the counter "" | Type a name for the counter.
2: Start a timer | Start the timer "" at 60 seconds | Type a name for the timer.
2: Turn buildings on or off | Turn on the depot
2: Show or hide contacts | Show the depot as a contact
2: Change a building's picture | Give the depot the plain picture
2: Put salvage in a building | Put salvage in the depot: none | Choose the parts.
2: Give the player a strike | Give the player 1 small artillery strike
2: Play a sound | Play the sound of the alarm
2: Close repair bays | Close no repair bay | No building has a name yet. Pick one on the map.
2: End the mission | End the mission: it is won
)";

    /// <summary>A map with a text's mission on it.</summary>
    struct Map
    {
        explicit Map(std::string_view text)
        {
            const MCMissionReading reading = MCReadMission(text);
            REQUIRE_EQ(LinesOf(reading.Mistakes), "");
            MakeMap(Document, reading.Mission);
            putMission(*Document.map, reading.Mission);
        }

        EditorMap& Get() const { return *Document.map; }

        MapDocument Document;
    };

    std::string Found(const EventsEdit& edit)
    {
        std::string lines;

        for (const EventFinding& finding : edit.findings())
        {
            const std::string at =
                finding.line.has_value()
                    ? std::format("[{}/{}]", static_cast<int32_t>(finding.line->list), finding.line->line)
                    : std::string();
            lines += std::format("{}{}{}\n", finding.isWarning ? "warning " : "", at,
                                 eventFindingText(edit.mission(), finding));
        }

        return lines;
    }

    size_t KindNamed(const EventPartEdit& part, std::string_view name)
    {
        const std::vector<std::string_view> kinds = part.kinds();
        const auto found = std::ranges::find(kinds, name);
        REQUIRE(found != kinds.end());
        return static_cast<size_t>(found - kinds.begin());
    }

    EventSetting SettingOf(const EventPartEdit& part, EventSettingId id)
    {
        const std::vector<EventSetting> settings = part.settings();
        const auto found = std::ranges::find(settings, id, &EventSetting::id);
        REQUIRE(found != settings.end());
        return *found;
    }

    std::string NamesOf(const EventSetting& setting)
    {
        std::string names;

        for (const EventName& name : setting.names)
        {
            names += std::format("{}{} ({}{}{})\n", name.isTicked ? "*" : "", name.name, name.type,
                                 name.side.empty() ? "" : ", ", name.side);
        }

        return names;
    }

    std::string Listed(const std::vector<std::string>& texts)
    {
        std::string lines;

        for (const std::string& text : texts)
        {
            lines += text + "\n";
        }

        return lines;
    }

    std::string Said(const EventPartEdit& part, const MCMissionSource& mission)
    {
        return eventPartSentence(part.part(), mission);
    }

    constexpr std::array<EventList, 3> Lists = {EventList::When, EventList::OnlyIf, EventList::Do};
}

TEST_CASE("Events box: a mission's events come back as they were, each line opened and closed too")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-same");

    for (const std::string_view text : {MatchText, SoloText})
    {
        const Map map(text);
        const std::vector<MCMissionEvent> before = map.Get().events;
        const std::string written = MCMissionText(missionOf(map.Get()));
        EventsEdit edit(map.Get());
        CHECK(!edit.isChanged());
        CHECK(!edit.unfinished().has_value());

        for (size_t event = 0; event < before.size(); event++)
        {
            for (const EventList list : Lists)
            {
                for (size_t line = 0; line < edit.sentences(event, list).size(); line++)
                {
                    if (!edit.canEditLine(event, {list, line}))
                    {
                        FAIL(edit.sentences(event, list)[line]);
                        continue;
                    }

                    EventPartEdit part = edit.editLine(event, list, line);
                    CHECK_EQ(part.mistake(), "");
                    // A look at another kind and back changes nothing.
                    const size_t kind = part.kind();
                    part.setKind(kind == 0 ? 1 : 0);
                    part.setKind(kind);
                    CHECK_EQ(edit.setLine(event, list, line, part.part()), line);
                }
            }
        }

        CHECK(edit.events() == before);
        CHECK(!edit.isChanged());
        map.Get().events = edit.events();
        CHECK_EQ(MCMissionText(missionOf(map.Get()), written), written);
    }
}

TEST_CASE("Events box: a new line of every kind reads, and its text reads back")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-new");
    std::string offered;

    for (const std::string_view text : {MatchText, SoloText})
    {
        const Map map(text);
        EventsEdit edit(map.Get());
        const size_t event = edit.add(std::nullopt);
        CHECK_EQ(edit.events()[event].Name, text == MatchText ? "event 3" : "event 2");
        offered += text == MatchText ? "a match\n" : "a solo mission\n";

        for (const EventList list : Lists)
        {
            for (size_t kind = 0; kind < edit.editLine(event, list, std::nullopt).kinds().size(); kind++)
            {
                EventPartEdit part = edit.editLine(event, list, std::nullopt);
                part.setKind(kind);
                CHECK_EQ(part.kind(), kind);
                const std::string mistake = part.mistake();
                offered += std::format("{}: {} | {}{}\n", static_cast<int32_t>(list), part.kinds()[kind],
                                       Said(part, edit.mission()), mistake.empty() ? "" : " | " + mistake);

                if (mistake.empty())
                {
                    edit.setLine(event, list, std::nullopt, part.part());
                }
            }
        }

        // What starts right is written, and read as it is.
        const MCMissionReading reading = MCReadMission(MCMissionText(edit.mission()));
        CHECK_EQ(LinesOf(reading.Mistakes), "");
        CHECK(reading.Mission.Events == edit.events());
    }

    CHECK_EQ(offered, NewLines);
}

/// <summary>
/// Whatever is chosen in a line, a number that is taken out of it or is past its ends is asked for: none goes to the mission
/// as it was before, or as 0.
/// </summary>
TEST_CASE("Events box: a number that is emptied or too great is asked for, in every kind of line")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-numbers");
    size_t numbers = 0;

    const auto checkNumbers = [&numbers](const EventPartEdit& part, size_t place)
    {
        if (!part.mistake().empty())
        {
            return;
        }

        for (const EventSetting& setting : part.settings())
        {
            if (setting.kind != EventSettingKind::Number)
            {
                continue;
            }

            const MCTest::Scope scope(std::format("{}: {}", part.kinds()[place], setting.caption));
            numbers++;

            for (const std::optional<int32_t> value :
                 {std::optional<int32_t>(), std::optional(setting.least - 1), std::optional(setting.most + 1)})
            {
                EventPartEdit changed = part;
                changed.setValue(setting.id, value);
                CHECK(changed.mistake().contains(": t") || changed.mistake().contains(": there is only"));

                // A picture without a number is the building's plain one.
                if (part.kinds()[place] == "Change a building's picture")
                {
                    continue;
                }

                // Back from another kind, it is asked for still.
                const std::string mistake = changed.mistake();
                changed.setKind(place == 0 ? 1 : 0);
                changed.setKind(place);
                CHECK_EQ(changed.mistake(), mistake);
            }
        }
    };

    for (const std::string_view text : {MatchText, SoloText})
    {
        const Map map(text);
        EventsEdit edit(map.Get());
        const size_t event = edit.add(std::nullopt);

        for (const EventList list : Lists)
        {
            for (size_t kind = 0; kind < edit.editLine(event, list, std::nullopt).kinds().size(); kind++)
            {
                EventPartEdit part = edit.editLine(event, list, std::nullopt);
                part.setKind(kind);
                checkNumbers(part, kind);

                for (const EventSetting& setting : part.settings())
                {
                    for (size_t choice = 0; setting.kind == EventSettingKind::Choice && choice < setting.choices.size();
                         choice++)
                    {
                        EventPartEdit chosen = part;
                        chosen.setValue(setting.id, static_cast<int32_t>(choice));
                        checkNumbers(chosen, kind);
                    }
                }
            }
        }
    }

    constexpr size_t Fewest = 40;
    CHECK(numbers >= Fewest);
}

TEST_CASE("Events box: a counter's number is shown again where another change makes it another")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    enum Change : int32_t
    {
        Add,
        TakeAway,
        SetTo,
        ByChance
    };

    const MCEditorTestGame game("events-edit-counter");
    const Map map(SoloText);
    EventsEdit edit(map.Get());
    EventPartEdit part = edit.editLine(edit.add(std::nullopt), EventList::Do, std::nullopt);
    const std::vector<std::string_view> kinds = part.kinds();
    part.setKind(static_cast<size_t>(std::ranges::find(kinds, "Change a counter") - kinds.begin()));
    const auto number = [](const EventPartEdit& of) { return of.settings().back().value; };

    for (const Change from : {Add, TakeAway, SetTo, ByChance})
    {
        for (const Change to : {Add, TakeAway, SetTo, ByChance})
        {
            const MCTest::Scope scope(
                std::format("from {} to {}", static_cast<int32_t>(from), static_cast<int32_t>(to)));
            EventPartEdit before = part;
            before.setValue(EventSettingId::Change, from);
            before.setValue(EventSettingId::Number, from == ByChance ? 1 : 0);
            EventPartEdit after = before;
            after.setValue(EventSettingId::Change, to);
            // The box makes its fields again where their shapes are others.
            CHECK(number(after) == number(before) ||
                  EventSettings::shapesOf(after.settings()) != EventSettings::shapesOf(before.settings()));
        }
    }
}

TEST_CASE("Events box: events are added, copied, named, moved and taken out")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-list");
    const Map map(MatchText);
    EventsEdit edit(map.Get());
    const auto names = [&edit]
    {
        std::string all;

        for (const MCMissionEvent& event : edit.events())
        {
            all += event.Name + ";";
        }

        return all;
    };

    CHECK_EQ(edit.copy(1), 2U);
    CHECK_EQ(edit.copy(1), 2U);
    CHECK_EQ(names(), "asks;acts;acts 3;acts 2;");
    CHECK_EQ(edit.move(2, 1), 3U);
    CHECK_EQ(edit.move(3, 1), 3U);
    CHECK_EQ(edit.move(0, -1), 0U);
    CHECK_EQ(names(), "asks;acts;acts 2;acts 3;");
    edit.remove(3);
    CHECK_EQ(edit.add(0), 1U);
    CHECK_EQ(names(), "asks;event 4;acts;acts 2;");

    // The events that come after one know its new name, those in "any of these" and "not" too.
    CHECK_EQ(edit.nameMistake(2, ""), "Give the event a name.");
    CHECK_EQ(edit.nameMistake(2, "asks"), "Another event has this name.");
    CHECK_EQ(edit.nameMistake(2, "acts"), "");
    CHECK_EQ(edit.nameMistake(2, std::string(41, 'x')), "The name is too long.");
    // Its letters count, as the mission's text has it, not their bytes.
    std::string accented;

    for (int32_t letter = 0; letter < 40; letter++)
    {
        accented += "\u00e9";
    }

    CHECK_EQ(edit.nameMistake(2, accented), "");
    CHECK_EQ(edit.nameMistake(2, accented + "x"), "The name is too long.");
    edit.rename(2, "the tower falls");
    CHECK_EQ(edit.sentences(0, EventList::When)[11], "3 seconds have passed since \"the tower falls\"");
    CHECK_EQ(edit.sentences(0, EventList::OnlyIf)[1], "None of these: (any of these: the mission has run for 1:00; 5 % "
                                                      "of the time); \"the tower falls\" has happened");

    // A name an event still waits for isn't given to another once its own is gone; a copy's cut name keeps whole letters.
    {
        EventsEdit other(map.Get());
        other.rename(1, "event 2");
        other.remove(1);
        other.add(std::nullopt);
        CHECK_EQ(other.events().back().Name, "event 3");
        other.rename(1, std::string(37, 'x') + "\u00e9\u00e9");
        CHECK_EQ(other.events()[other.copy(1)].Name, std::string(37, 'x') + "\u00e9 2");
    }

    CHECK_EQ(edit.summary(2), "Wake the sleeper (and 14 more)");
    CHECK_EQ(edit.summary(0), "Sound the alarm");
    CHECK_EQ(edit.summary(1), "Nothing yet");

    // A line moves within its list, and is taken out of it.
    CHECK_EQ(edit.moveLine(0, {EventList::When, 0}, 1), 1U);
    CHECK_EQ(edit.moveLine(0, {EventList::When, 1}, -1), 0U);
    edit.removeLine(0, {EventList::OnlyIf, 0});
    CHECK_EQ(edit.sentences(0, EventList::OnlyIf).size(), 1U);
    edit.setTimes(0, EventTimes::Once);
    CHECK(!edit.events()[0].Again);
    CHECK(edit.isChanged());

    // One step to undo, whatever was done in the box.
    const std::vector<MCMissionEvent> before = map.Get().events;
    EventsAction action("Events", map.Get());
    map.Get().events = edit.events();
    CHECK(action.undo());
    CHECK(map.Get().events == before);
    CHECK(action.redo());
    CHECK(map.Get().events == edit.events());
}

TEST_CASE("Events box: a mistake is said of its own event and line, and in the problems too")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-wrong");
    const Map map(R"({
  "format": 1, "kind": "match", "title": "Wrong",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": { "plant": { "type": "Processing Plant", "at": [160, 250] } },
  "units": { "awake": { "type": "Bulldog", "at": [150, 200], "side": "team 1", "orders": { "do": "none" } } },
  "events": {
    "one": { "when": { "destroyed": "plant" }, "do": { "alarm": "on" } },
    "two": { "when": { "after": "one" }, "do": { "alarm": "off" } }
  },
  "objectives": { "team 1": [{ "do": "decided by events" }], "team 2": [{ "do": "destroy all enemies" }] }
})");
    EditorMap& edited = map.Get();
    CHECK_EQ(Found(EventsEdit(edited)), "warning No event decides objective 1 of team 1\n");

    edited.events[0].When.push_back({.Ask = MCEventAsk::TimeLeft, .Seconds = 60});
    edited.events[0].Do.push_back({.Act = MCEventAct::Wake, .Units = {"awake", "nobody"}});
    edited.events[0].Do.push_back({.Act = MCEventAct::BringIn, .Units = {"awake"}});
    edited.events[1].OnlyIf.push_back(
        {.Ask = MCEventAsk::Not, .Among = {{.Ask = MCEventAsk::Captured, .Things = {{.Name = "lost"}}}}});
    edited.events[1].Do.push_back({.Act = MCEventAct::Gate, .Things = {{.Name = "plant"}}});
    edited.events[1].Do.push_back({.Act = MCEventAct::Destroy, .Things = {{.Cell = MCMapCell{30, 31}}}});
    edited.events.push_back({.Name = "three"});
    edited.events.push_back(
        {.Name = "four", .When = {{.Ask = MCEventAsk::After, .Event = "four"}}, .Do = {{.Act = MCEventAct::Alarm}}});
    const EventsEdit edit(edited);
    const std::string found = Found(edit);
    CHECK_EQ(found, "[0/1]\"one\": the mission has no time limit\n"
                    "[2/1]\"one\": awake isn't asleep: choose Asleep until woken in its settings\n"
                    "[2/2]\"one\": awake is in play without it: choose Out of play in its settings\n"
                    "[1/0]\"two\": no building is named \"lost\"\n"
                    "[2/1]\"two\": plant is a \"Processing Plant\", not a gate\n"
                    "[2/2]\"two\": there is no wall or bridge at [30, 31]\n"
                    "\"three\": it needs something that sets it off\n"
                    "\"three\": it needs something to do\n"
                    "[0/0]\"four\": an event can't come after itself\n"
                    "warning \"four\": it can't happen: it waits for \"four\", which can't\n"
                    "warning No event decides objective 1 of team 1\n");
    CHECK_EQ(edit.findingsOf(0).size(), 3U);
    CHECK_EQ(edit.findingsOf(1, EventLine{EventList::Do, 1}).size(), 1U);
    CHECK_EQ(edit.findingsOf(1, EventLine{EventList::Do, 0}).size(), 0U);
    // Only the event that waits for nothing and does nothing can't be left so.
    REQUIRE(edit.unfinished().has_value());
    CHECK_EQ(*edit.unfinished()->event, 2U);

    const std::vector<std::string> mistakes = eventMistakes(edited);
    CHECK_EQ(mistakes.size(), 9U);
    CHECK_EQ(mistakes.front(), "\"one\": the mission has no time limit.");
}

TEST_CASE("Events box: a mission the editor kept comes back with its events, a mistaken one too")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-kept");
    const Map map(MatchText);
    EditorMap& edited = map.Get();
    // The first waits for the second, which goes.
    edited.events.pop_back();
    const MCMissionSource kept = missionOf(edited);
    const std::string text = MCMissionText(kept);
    CHECK(!MCReadMission(text).Mistakes.empty());
    putMission(edited, MCReadMission(MatchText).Mission);
    CHECK_EQ(edited.events.size(), 2U);
    REQUIRE(putKeptMission(edited, text));
    CHECK(missionOf(edited) == kept);

    // Orders and objectives half made come back as they were too, and the events with them.
    MCMissionSource half = kept;
    half.Units.front().Orders = {.Do = MCUnitOrder::Sentry};
    half.Units.front().Then = {{.Do = MCUnitOrder::Sentry}};
    half.Objectives[0].push_back({.Do = MCObjectiveKind::DestroyEnemies});
    CHECK(LinesOf(MCReadMission(MCMissionText(half)).Mistakes).contains("never ends"));
    REQUIRE(putKeptMission(edited, MCMissionText(half)));
    CHECK(missionOf(edited) == half);
    REQUIRE(putKeptMission(edited, text));

    // A word or a number that nothing has leaves the map as it is.
    MCMissionSource wrong = kept;
    wrong.Units.front().Type = "Nothing";
    CHECK(!putKeptMission(edited, MCMissionText(wrong)));
    CHECK(!putKeptMission(edited, text.substr(0, text.size() / 2)));
    CHECK(missionOf(edited) == kept);

    // A building with a side that nothing but an event takes: without the events it couldn't have one.
    std::string sided(MatchText);
    constexpr std::string_view Depot = R"("depot": { "type": "Processing Plant", "at": [160, 200])";
    sided.replace(sided.find(Depot), Depot.size(), std::string(Depot) + R"(, "side": "team 2")");
    const MCMissionReading reading = MCReadMission(sided);
    CHECK_EQ(LinesOf(reading.Mistakes), "");
    putMission(edited, reading.Mission);
    const MCMissionSource withSide = missionOf(edited);
    putMission(edited, MCReadMission(MatchText).Mission);
    REQUIRE(putKeptMission(edited, MCMissionText(withSide)));
    CHECK_EQ(MCMissionText(missionOf(edited)), MCMissionText(withSide));
    const auto depot = std::ranges::find(withSide.Buildings, "depot", &MCMissionBuilding::Name);
    REQUIRE(depot != withSide.Buildings.end());
    CHECK(depot->Side.has_value());
    CHECK_EQ(edited.events.size(), 2U);
}

TEST_CASE("Events box: a condition's settings are the map's own things, and say what is missing")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-ask");
    const Map map(MatchText);
    EditorMap& edited = map.Get();
    PutBuilding(edited, "Processing Plant", 60, 60);
    const EventsEdit edit(edited);
    const MCMissionSource& mission = edit.mission();

    // Near: a building of the map's, or any place by its cell; of units, a side's or some by their names.
    EventPartEdit near = edit.editLine(0, EventList::When, std::nullopt);
    CHECK_EQ(Said(near, mission), "One of team 1's units is within 100 m of the depot");
    CHECK_EQ(Listed(SettingOf(near, EventSettingId::Place).choices),
             "depot (Processing Plant)\ngate (Large Gate)\nplant (Processing Plant)\nA place by its cell\n");
    near.setValue(EventSettingId::Place, 3);
    CHECK_EQ(near.mistake(), "Type a column and a row, or pick the place on the map.");
    near.setCell(EventSettingId::PlaceCell, 9999, 3);
    CHECK_EQ(near.mistake(), "That place is off the map.");
    near.setCell(EventSettingId::PlaceCell, 230, 118);
    near.setValue(EventSettingId::Within, std::nullopt);
    CHECK_EQ(near.mistake(), "Within: type a number from 1 to 5000.");
    near.setValue(EventSettingId::Within, 60);
    CHECK_EQ(Listed(SettingOf(near, EventSettingId::Force).choices), "Team 1\nTeam 2\nThird side\nThese units\n");
    near.setValue(EventSettingId::Force, 3);
    CHECK_EQ(near.mistake(), "Tick a unit.");
    CHECK_EQ(NamesOf(SettingOf(near, EventSettingId::Units)), "late (Bulldog, Team 1)\nprey (Sedan, Team 2)\n"
                                                              "sleeper (Bulldog, Team 1)\ntaker (Bulldog, Team 1)\n");
    near.setTicked(EventSettingId::Units, 3, true);
    near.setTicked(EventSettingId::Units, 1, true);
    near.setValue(EventSettingId::HowMany, 1);
    near.setValue(EventSettingId::Number, 3);
    CHECK_EQ(near.mistake(), "At least: type a number from 1 to 2.");
    near.setValue(EventSettingId::Number, std::nullopt);
    CHECK_EQ(near.mistake(), "At least: type a number from 1 to 2.");
    near.setValue(EventSettingId::Number, 2);
    CHECK_EQ(Said(near, mission),
             "At least 2 of these units are within 60 m of the place at [230, 118]: the taker and the prey");
    near.setValue(EventSettingId::HowMany, 0);
    near.setNot(true);
    CHECK_EQ(near.mistake(), "");
    CHECK_EQ(Said(near, mission),
             "Not all of these units are within 60 m of the place at [230, 118]: the taker and the prey");

    // Picked on the map: a building without a name is given one, and what stands nowhere is a place.
    near.setPicked(EventSettingId::Place, {60, 60});
    CHECK_EQ(SettingOf(near, EventSettingId::Place).choices.size(), 5U);
    CHECK_EQ(std::get<MCEventCondition>(near.part()).Among[0].Things[0].Name, "Processing Plant 1");
    near.setPicked(EventSettingId::Place, {10, 12});
    CHECK_EQ(SettingOf(near, EventSettingId::PlaceCell).row, 12);

    // Captured: what can be, by a side or anyone.
    EventPartEdit captured = edit.editLine(0, EventList::When, std::nullopt);
    captured.setKind(KindNamed(captured, "A building is captured"));
    CHECK_EQ(Listed(SettingOf(captured, EventSettingId::Force).choices), "Team 1\nTeam 2\nThird side\nAnyone\n");
    CHECK_EQ(Said(captured, mission), "The depot is captured");
    captured.setPicked(EventSettingId::Place, {220, 180});
    CHECK_EQ(captured.mistake(), "Large Gate can't be captured.");
    captured.setPicked(EventSettingId::Place, {10, 12});
    CHECK_EQ(captured.mistake(), "No building stands there.");
    captured.setValue(EventSettingId::Force, 1);
    CHECK_EQ(Said(captured, mission), "The depot is captured by team 2");

    // Destroyed: so many of those ticked.
    EventPartEdit destroyed = edit.editLine(0, EventList::When, std::nullopt);
    destroyed.setKind(KindNamed(destroyed, "Buildings are destroyed"));
    CHECK_EQ(destroyed.mistake(), "Tick a building.");
    destroyed.setTicked(EventSettingId::Things, 2, true);
    destroyed.setPicked(EventSettingId::Things, {160, 200});
    CHECK_EQ(Said(destroyed, mission), "The plant and the depot are destroyed");
    destroyed.setTicked(EventSettingId::Things, 2, false);
    CHECK_EQ(Said(destroyed, mission), "The depot is destroyed");

    // A clock while it's typed.
    EventPartEdit time = edit.editLine(0, EventList::When, std::nullopt);
    time.setKind(KindNamed(time, "The mission has run for a time"));
    time.setText(EventSettingId::Clock, "2:");
    CHECK_EQ(time.mistake(), "Type minutes and seconds, as 2:30.");
    CHECK_EQ(SettingOf(time, EventSettingId::Clock).text, "2:");
    time.setText(EventSettingId::Clock, "2:30");
    CHECK_EQ(Said(time, mission), "The mission has run for 2:30");
    time.setText(EventSettingId::Clock, "0:00");
    CHECK_EQ(time.mistake(), "");

    // Any of these: conditions with an edit of their own, a list among them too.
    EventPartEdit any = edit.editLine(0, EventList::OnlyIf, 1);
    CHECK(any.isNot());
    CHECK_EQ(any.among().size(), 2U);
    CHECK(any.canEditAmong(0));
    CHECK(any.canEditAmong(1));
    EventPartEdit one = any.editAmong(1);
    CHECK(std::ranges::contains(one.kinds(), "Any of these"));
    CHECK(!std::ranges::contains(one.kinds(), "All of these"));
    one.setValue(EventSettingId::Seconds, 7);
    any.setAmong(1, one.part());
    any.setAmong(std::nullopt, any.editAmong(std::nullopt).part());
    CHECK_EQ(Listed(any.among()), "Any of these: the mission has run for 1:00; 5 % of the time\n"
                                  "7 seconds have passed since \"acts\"\n"
                                  "One of team 1's units is within 100 m of the depot\n");
    any.removeAmong(0);
    any.removeAmong(0);
    any.removeAmong(0);
    CHECK_EQ(any.mistake(), "Add a condition.");
    CHECK_EQ(any.settings().front().caption, "None of these may be so");
    any.setNot(false);
    CHECK_EQ(any.settings().front().caption, "One of these is enough");
}

TEST_CASE("Events box: an action's settings are the map's own things, and say what is missing")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-act");
    const Map map(MatchText);
    const EventsEdit edit(map.Get());
    const MCMissionSource& mission = edit.mission();
    EventPartEdit act = edit.editLine(0, EventList::Do, std::nullopt);
    CHECK(!act.canBeNot());
    CHECK_EQ(Said(act, mission), "The computer's voice to both teams: Objective complete");
    act.setValue(EventSettingId::State, 3);
    act.setValue(EventSettingId::Team, 2);
    CHECK_EQ(Said(act, mission), "The computer's voice to team 2: Two minutes left");

    // Only units asleep wake, and only those out of play come in; one of another kind keeps its place in the list.
    act.setKind(KindNamed(act, "Wake units"));
    CHECK_EQ(NamesOf(SettingOf(act, EventSettingId::Units)), "*sleeper (Bulldog, Team 1)\n");
    act.setPicked(EventSettingId::Units, {250, 100});
    CHECK_EQ(act.mistake(), "prey isn't asleep: choose Asleep until woken in its settings.");
    CHECK_EQ(NamesOf(SettingOf(act, EventSettingId::Units)), "*sleeper (Bulldog, Team 1)\n");
    act.setPicked(EventSettingId::Units, {10, 10});
    CHECK_EQ(act.mistake(), "No unit stands there.");
    act.setPicked(EventSettingId::Units, {100, 165});
    CHECK_EQ(act.mistake(), "");
    act.setKind(KindNamed(act, "Bring in units"));
    CHECK_EQ(NamesOf(SettingOf(act, EventSettingId::Units)), "*late (Bulldog, Team 1)\n");
    act.setPicked(EventSettingId::Units, {100, 165});
    CHECK_EQ(act.mistake(), "sleeper is in play without it: choose Out of play in its settings.");

    act.setKind(KindNamed(act, "Open or close gates"));
    CHECK_EQ(NamesOf(SettingOf(act, EventSettingId::Things)), "*gate (Large Gate, Neutral)\n");
    act.setPicked(EventSettingId::Things, {160, 200});
    CHECK_EQ(act.mistake(), "Processing Plant isn't a gate.");
    act.setValue(EventSettingId::State, 1);
    CHECK_EQ(Said(act, mission), "Keep the gate closed");

    act.setKind(KindNamed(act, "Change a building's side"));
    CHECK_EQ(Listed(SettingOf(act, EventSettingId::State).choices), "Team 1\nTeam 2\nThird side\nNeutral\n");
    act.setTicked(EventSettingId::Things, 0, true);
    act.setValue(EventSettingId::State, 2);
    CHECK_EQ(Said(act, mission), "Give the depot to the third side");
    CHECK_EQ(*SettingOf(act, EventSettingId::State).value, 2);

    act.setKind(KindNamed(act, "Move an objective's marker"));
    CHECK_EQ(Listed(SettingOf(act, EventSettingId::Objective).choices),
             "Objective 1 of team 1 (Win)\nObjective 2 of team 1 (decided by events)\n"
             "Objective 1 of team 2 (destroy all enemies)\n");
    CHECK_EQ(act.mistake(), "Type a column and a row, or pick the place on the map.");
    act.setPicked(EventSettingId::MarkerCell, {10, 11});
    act.setValue(EventSettingId::Objective, 2);
    CHECK_EQ(Said(act, mission), "Move the marker of objective 1 of team 2 (destroy all enemies) to [10, 11]");

    act.setKind(KindNamed(act, "Show a message"));
    CHECK_EQ(act.mistake(), "Type the message.");
    act.setText(EventSettingId::Line, "Hold the tower.");
    act.setValue(EventSettingId::Team, 1);
    CHECK_EQ(Said(act, mission), "Say to team 1: Hold the tower.");

    act.setKind(KindNamed(act, "Make an earthquake"));
    act.setPicked(EventSettingId::Place, {10, 11});
    CHECK_EQ(Said(act, mission), "Make an earthquake of 100 % within 500 m of the place at [10, 11]");
    act.setValue(EventSettingId::Number, 0);
    CHECK(!act.mistake().empty());
    act.setValue(EventSettingId::Number, 40);
    act.setValue(EventSettingId::Within, 200);
    CHECK_EQ(Said(act, mission), "Make an earthquake of 40 % within 200 m of the place at [10, 11]");

    act.setKind(KindNamed(act, "Wait"));
    act.setText(EventSettingId::Clock, "0:00");
    CHECK_EQ(act.mistake(), "Type minutes and seconds, as 2:30.");
    act.setText(EventSettingId::Clock, "1:30");
    CHECK_EQ(Said(act, mission), "Wait 1:30");
}

/// <summary>A solo mission shows a place to the player, or to the enemy.</summary>
TEST_CASE("Events box: a solo mission's place is shown to one side")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-shown");
    const Map map(SoloText);
    const EventsEdit edit(map.Get());
    const MCMissionSource& mission = edit.mission();
    EventPartEdit act = edit.editLine(0, EventList::Do, std::nullopt);
    act.setKind(KindNamed(act, "Show a place on the map"));
    CHECK_EQ(Listed(SettingOf(act, EventSettingId::Team).choices), "The player\nThe enemy\n");
    CHECK_EQ(SettingOf(act, EventSettingId::Team).value.value_or(-1), 0);
    CHECK_EQ(Said(act, mission), "Show the player the map within 100 m of the depot");
    act.setValue(EventSettingId::Team, 1);
    CHECK_EQ(SettingOf(act, EventSettingId::Team).value.value_or(-1), 1);
    CHECK_EQ(Said(act, mission), "Show the enemy the map within 100 m of the depot");
    act.setValue(EventSettingId::Team, 0);
    CHECK_EQ(Said(act, mission), "Show the player the map within 100 m of the depot");
}

/// <summary>
/// A solo mission's condition near a place counts units that are awake, or any, wherever they are: units by name, or one of
/// a side.
/// </summary>
TEST_CASE("Events box: units near a place are counted in any state where a solo mission's condition says so")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Kind = "Units are near a place";
    constexpr int32_t AllOfThem = 0;
    const MCEditorTestGame game("events-edit-any-state");
    const Map map(SoloText);
    EventsEdit edit(map.Get());
    EventPartEdit near = edit.editLine(0, EventList::When, std::nullopt);
    near.setKind(KindNamed(near, Kind));
    CHECK_EQ(Listed(SettingOf(near, EventSettingId::Awake).choices), "Units that are awake\nUnits in any state\n");
    CHECK_EQ(SettingOf(near, EventSettingId::Awake).value.value_or(-1), 0);
    CHECK(!Said(near, edit.mission()).contains("in any state"));
    near.setValue(EventSettingId::Awake, 1);
    CHECK_EQ(SettingOf(near, EventSettingId::Awake).value.value_or(-1), 1);
    CHECK(Said(near, edit.mission()).ends_with(", in any state"));
    CHECK(std::get<MCEventCondition>(near.part()).IsAnyState);
    edit.setLine(0, EventList::When, std::nullopt, near.part());
    const MCMissionReading reading = MCReadMission(MCMissionText(edit.mission()));
    CHECK_EQ(LinesOf(reading.Mistakes), "");
    CHECK(reading.Mission.Events == edit.events());

    // All of a side are only counted awake.
    near.setValue(EventSettingId::HowMany, AllOfThem);
    CHECK(!std::ranges::contains(near.settings(), EventSettingId::Awake, &EventSetting::id));
    CHECK(!std::get<MCEventCondition>(near.part()).IsAnyState);

    const Map match(MatchText);
    const EventsEdit others(match.Get());
    EventPartEdit theirs = others.editLine(0, EventList::When, std::nullopt);
    theirs.setKind(KindNamed(theirs, Kind));
    CHECK(!std::ranges::contains(theirs.settings(), EventSettingId::Awake, &EventSetting::id));
}

/// <summary>A train's speed is offered where the mission has trains, and by their numbers.</summary>
TEST_CASE("Events box: a train's speed is set in a mission that has trains")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Kind = "Set a train's speed";
    constexpr std::string_view Events = "\"events\": {";
    const MCEditorTestGame game("events-edit-trains");
    const Map without(SoloText);
    const EventsEdit none(without.Get());
    CHECK(!std::ranges::contains(none.editLine(0, EventList::Do, std::nullopt).kinds(), Kind));

    std::string text(SoloText);
    text.insert(text.find(Events), R"("train cars": [
    { "file": "engine", "x": -640, "y": 1280, "rotation": 45 },
    { "file": "trainone", "train": 2, "x": 640, "y": 1280, "rotation": 45 }
  ],
  )");
    const Map map(text);
    EventsEdit edit(map.Get());
    EventPartEdit act = edit.editLine(0, EventList::Do, std::nullopt);
    act.setKind(KindNamed(act, Kind));
    CHECK_EQ(act.mistake(), "");
    CHECK_EQ(Said(act, edit.mission()), "Run train 1 at 8 m/s");
    CHECK_EQ(Listed(SettingOf(act, EventSettingId::Train).choices), "Train 1\nTrain 2\n");
    act.setValue(EventSettingId::Number, MCEventLimit::TrainSpeed + 1);
    CHECK_EQ(act.mistake(), "Speed: type a number from 0 to 45.");
    act.setValue(EventSettingId::Number, std::nullopt);
    CHECK_EQ(act.mistake(), "Speed: type a number from 0 to 45.");
    act.setValue(EventSettingId::Number, 0);
    act.setValue(EventSettingId::Train, 1);
    CHECK_EQ(Said(act, edit.mission()), "Stop train 2");
    CHECK_EQ(act.mistake(), "");
    edit.setLine(0, EventList::Do, std::nullopt, act.part());
    CHECK_EQ(Found(edit), "");
    const MCMissionReading reading = MCReadMission(MCMissionText(edit.mission()));
    CHECK_EQ(LinesOf(reading.Mistakes), "");
    CHECK(reading.Mission.Events == edit.events());

    // The second has no engine to pull it.
    act.setValue(EventSettingId::Number, 12);
    const size_t line = edit.events()[0].Do.size() - 1;
    edit.setLine(0, EventList::Do, line, act.part());
    CHECK_EQ(Found(edit), "warning \"strikes\": it can't move train 2, which has no engine\n");

    // The mission's text can take the train away. The line says so, and can still be changed.
    map.Get().events = edit.events();
    auto& cars = static_cast<SingleMap&>(map.Get()).trainCars;
    cars.pop_back();
    const EventsEdit after(map.Get());
    CHECK_EQ(Found(after), std::format("[2/{}]\"strikes\": there's no train 2\n", line));
    CHECK_EQ(after.editLine(0, EventList::Do, line).mistake(), "Choose a train.");
    cars.clear();
    const EventsEdit last(map.Get());
    const EventPartEdit gone = last.editLine(0, EventList::Do, line);
    CHECK_EQ(gone.kinds()[gone.kind()], Kind);
    CHECK_EQ(gone.mistake(), "The mission has no trains.");
}

TEST_CASE("Events box: a thing without a name is never given one that an event has for a thing that is gone")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-names");
    const Map map(MatchText);
    EditorMap& edited = map.Get();
    // An event waits for a building that was deleted, and the plant beside it has no name yet.
    constexpr std::string_view Gone = "Processing Plant 1";
    MCEventCondition gone{.Ask = MCEventAsk::Destroyed};
    gone.Things.push_back({.Name = std::string(Gone), .Cell = std::nullopt});
    edited.events.front().When.push_back(gone);
    PutBuilding(edited, "Processing Plant", 60, 60);
    EditorObject* const plant = buildingOn(edited, {.Col = 60, .Row = 60});
    REQUIRE(plant != nullptr);
    CHECK_EQ(plant->name, "");
    const EventsEdit edit(edited);
    EventPartEdit destroyed = edit.editLine(0, EventList::When, std::nullopt);
    destroyed.setKind(KindNamed(destroyed, "Buildings are destroyed"));
    destroyed.setPicked(EventSettingId::Things, {60, 60});
    CHECK_EQ(destroyed.mistake(), "");
    CHECK_EQ(plant->name, "Processing Plant 2");

    // Nor when a save names what has a part in the mission.
    plant->name.clear();
    plant->side = 1;
    const MCMissionSource mission = missionOf(edited);
    CHECK(!std::ranges::contains(mission.Buildings, Gone, &MCMissionBuilding::Name));
}

TEST_CASE("Events box: a building picked isn't given the name of one that is gone, taken out of the events since")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-taken-out");
    const Map map(MatchText);
    EditorMap& edited = map.Get();
    MCEventAction strike{.Act = MCEventAct::Strike};
    strike.Things.push_back({.Name = "Processing Plant 1", .Cell = std::nullopt});
    edited.events.front().Do.push_back(strike);
    PutBuilding(edited, "Processing Plant", 60, 60);
    EditorObject* const plant = buildingOn(edited, {.Col = 60, .Row = 60});
    REQUIRE(plant != nullptr);

    // The box can still be cancelled, or its changes undone: the strike is then back, on the plant that is gone.
    EventsEdit edit(edited);
    edit.removeLine(0, {EventList::Do, 1});
    EventPartEdit act = edit.editLine(0, EventList::Do, std::nullopt);
    act.setKind(KindNamed(act, "Call an artillery strike"));
    act.setPicked(EventSettingId::Place, {60, 60});
    CHECK_EQ(act.mistake(), "");
    CHECK_EQ(plant->name, "Processing Plant 2");
}

TEST_CASE("Events box: units ticked before a side was chosen have no part in the condition")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-side");
    const Map map(MatchText);
    EditorMap& edited = map.Get();
    EventsEdit edit(edited);
    constexpr int32_t TheseUnits = 3;

    for (const std::string_view kind : {"Few units are left", "Units are near a place"})
    {
        EventPartEdit part = edit.editLine(1, EventList::When, std::nullopt);
        part.setKind(KindNamed(part, kind));
        part.setValue(EventSettingId::Force, TheseUnits);
        part.setTicked(EventSettingId::Units, 1, true);
        CHECK_EQ(std::get<MCEventCondition>(part.part()).Units, std::vector<std::string>{"prey"});
        part.setValue(EventSettingId::Force, 1);
        CHECK(std::get<MCEventCondition>(part.part()).Units.empty());
        // They are ticked still if the choice goes back to them.
        EventPartEdit back = part;
        back.setValue(EventSettingId::Force, TheseUnits);
        CHECK_EQ(std::get<MCEventCondition>(back.part()).Units, std::vector<std::string>{"prey"});
        edit.setLine(1, EventList::When, std::nullopt, part.part());
    }

    // So one of them can go, and nothing is wrong with the condition.
    edited.events = edit.events();
    const auto prey = std::ranges::find(edited.movers, "prey", &EditorObject::name);
    REQUIRE(prey != edited.movers.end());
    (*prey)->name = "hunter";
    CHECK(EventsEdit(edited).findingsOf(1).empty());
}

TEST_CASE("Events box: a column typed without a row stays while its box is away or changes")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-half");
    const Map map(MatchText);
    const EventsEdit edit(map.Get());
    constexpr std::string_view TypeBoth = "Type a column and a row, or pick the place on the map.";
    EventPartEdit act = edit.editLine(0, EventList::Do, std::nullopt);
    act.setKind(KindNamed(act, "Move an objective's marker"));
    act.setCell(EventSettingId::MarkerCell, 120, std::nullopt);
    CHECK_EQ(act.mistake(), TypeBoth);
    CHECK(SettingOf(act, EventSettingId::MarkerCell).col == 120);
    CHECK(!SettingOf(act, EventSettingId::MarkerCell).row.has_value());
    act.setCell(EventSettingId::MarkerCell, 120, 90);
    CHECK_EQ(act.mistake(), "");
    // The other's emptied: what's left is no place, and isn't the last one's either.
    act.setCell(EventSettingId::MarkerCell, std::nullopt, 90);
    CHECK_EQ(act.mistake(), TypeBoth);
    CHECK(!std::get<MCEventAction>(act.part()).At.has_value());
    CHECK(SettingOf(act, EventSettingId::MarkerCell).row == 90);

    // A condition's place, while its side gives way to units by name; another place starts empty.
    EventPartEdit near = edit.editLine(0, EventList::When, std::nullopt);
    constexpr int32_t PlaceByCell = 3;
    near.setValue(EventSettingId::Place, PlaceByCell);
    near.setCell(EventSettingId::PlaceCell, 70, std::nullopt);
    near.setValue(EventSettingId::Force, 3);
    CHECK(SettingOf(near, EventSettingId::PlaceCell).col == 70);
    near.setValue(EventSettingId::Place, 0);
    near.setValue(EventSettingId::Place, PlaceByCell);
    CHECK(!SettingOf(near, EventSettingId::PlaceCell).col.has_value());
}

TEST_CASE("Events box: a mistake is said of its own event, whatever the events are called")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-paths");
    const Map map(MatchText);
    EditorMap& edited = map.Get();
    const MCEventCondition gone{.Ask = MCEventAsk::After, .Event = "gone"};
    const MCEventCondition start{.Ask = MCEventAsk::Time};
    const MCEventAction alarm{.Act = MCEventAct::Alarm};

    for (const bool isFirst : {true, false})
    {
        const MCMissionEvent waits{.Name = "A", .When = {gone}, .Do = {alarm}};
        const MCMissionEvent other{.Name = "A/when/1", .When = {start}, .Do = {alarm}};
        edited.events = isFirst ? std::vector{waits, other} : std::vector{other, waits};
        const EventsEdit edit(edited);
        CHECK_EQ(edit.findingsOf(isFirst ? 0 : 1, EventLine{EventList::When, 0}).size(), 1U);
        CHECK(edit.findingsOf(isFirst ? 1 : 0).empty());
    }
}

TEST_CASE("Events box: back from a pick, it says what the map is like by then")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("events-edit-refresh");
    const Map map(MatchText);
    EventsEdit edit(map.Get());
    CHECK_EQ(Found(edit), "");
    const auto sleeper = std::ranges::find(map.Get().movers, "sleeper", &EditorObject::name);
    REQUIRE(sleeper != map.Get().movers.end());
    (*sleeper)->name = "dreamer";
    edit.refresh();
    CHECK(Found(edit).contains("sleeper"));
    CHECK_EQ(edit.events().size(), 2U);
}

TEST_CASE("Events box: a kind of action it hasn't is shown and kept, not changed")
{
    const EventPartEdit::Where act = {.list = EventList::Do};
    CHECK(EventPartEdit::canEdit(MCEventAction{.Act = MCEventAct::Strike}, act));
    CHECK(!EventPartEdit::canEdit(MCEventAction{.Act = MCEventAct::Orders}, act));
    // One a later version has.
    CHECK(!EventPartEdit::canEdit(MCEventAction{.Act = static_cast<MCEventAct>(MCEventWords::Acts.size())}, act));
    const MCEventCondition chance{.Ask = MCEventAsk::Chance, .Number = 5};
    CHECK(!EventPartEdit::canEdit(chance, {.list = EventList::When}));
    CHECK(EventPartEdit::canEdit(chance, {.list = EventList::OnlyIf}));
    const MCEventCondition twice{.Ask = MCEventAsk::Not, .Among = {{.Ask = MCEventAsk::Not, .Among = {chance}}}};
    CHECK(!EventPartEdit::canEdit(twice, {.list = EventList::OnlyIf}));
}
#endif
