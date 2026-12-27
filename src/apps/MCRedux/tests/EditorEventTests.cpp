// Port-only (Redux HD; the workspace's SPEC-mission-events.md): the events the map editor writes into a mission's script,
// happening in a match map's preview (main/MCPreviewMap.h), where the script runs as its match's host runs it. Built as
// MissionFileTests.cpp is.
#ifndef _WIN32

#include "EditorPlayedMap.h"
#include "MCWavesMap.h"
#include "../../MCEditor/MultiMap.h"

#include "abl/MCAblEffects.h"
#include "abl/MCAblModule.h"
#include "ai/MCMoveGeometry.h"
#include "ai/MCTacticalOrder.h"
#include "engine/MCByteFlag.h"
#include "iface/MCBattleNotice.h"
#include "mission/MCEarthquake.h"
#include "mission/MCEventsScript.h"
#include "network/MCMapNeeds.h"
#include "network/MCMultiPlayer.h"
#include "object/MCArtillery.h"
#include "object/MCGate.h"
#include "object/MCGateType.h"
#include "object/MCMechWarrior.h"
#include "terrain/MCTerrain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace
{
    using namespace MCEditorPlay;

    /// <summary>
    /// A match whose events are each of a kind: by the clock, a capture, damage, a loss, units near and units left, with
    /// waits, one that can't happen and one that happens again.
    /// </summary>
    constexpr std::string_view Watched = R"({
  "format": 1,
  "kind": "match",
  "title": "Events",
  "description": "What happens on the map.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [160, 250] },
    "old": { "type": "Processing Plant", "at": [160, 230] },
    "depot": { "type": "Processing Plant", "at": [160, 200], "side": "team 2" },
    "hill": { "type": "Processing Plant", "at": [110, 200] },
    "gate": { "type": "Large Gate", "at": [220, 180] }
  },
  "units": {
    "taker": { "type": "Bulldog", "at": [150, 200], "side": "team 1", "orders": { "do": "none" } },
    "sleeper": {
      "type": "Bulldog", "at": [100, 165], "side": "team 1", "comes in at": "asleep",
      "orders": { "do": "go to", "path": [[115, 165]], "speed": "run" }
    },
    "late": { "type": "Bulldog", "at": [100, 185], "side": "team 1", "comes in at": "never", "orders": { "do": "none" } },
    "walker": {
      "type": "Harasser", "at": [230, 100], "side": "team 2",
      "orders": [
        { "do": "go to", "path": [[230, 118]], "speed": "run", "until": { "seconds": 15 } },
        { "do": "go to", "path": [[230, 100]], "speed": "run", "until": { "seconds": 15 } },
        { "do": "start over" }
      ]
    },
    "prey": { "type": "Sedan", "at": [250, 100], "side": "team 2", "orders": { "do": "none" } }
  },
  "events": {
    "first light": {
      "when": { "time": "0:05" },
      "do": [
        { "wake": "sleeper" }, { "say": "They \"wake\".", "to": "team 1" }, { "wait": "0:05" }, { "bring in": "late" }
      ]
    },
    "taken": {
      "when": { "captured": "depot", "by": "team 1" },
      "do": [
        { "side": "hill", "is": "team 1" }, { "damage": "plant", "to": 40 }, { "objective": 2, "of": "team 1", "is": "done" }
      ]
    },
    "hurt": {
      "when": [{ "damaged": "plant", "to": 30 }, { "after": "taken", "seconds": 3 }],
      "do": [{ "destroy": "old" }, { "marker": 1, "of": "team 1", "at": [180, 180] }]
    },
    "fell": {
      "when": { "destroyed": ["old", "plant"], "at least": 1 },
      "do": [{ "gate": "gate", "is": "closed" }, { "objective": 1, "of": "team 2", "is": "failed" }]
    },
    "stopped": {
      "when": { "time": "0:03" },
      "only if": { "captured": "depot" },
      "do": { "destroy": "hill" }
    },
    "passes": {
      "when": { "near": [230, 118], "within": 60, "who": ["walker"] },
      "again": true,
      "do": { "voice": "objective complete", "to": "team 1" }
    },
    "thinned": {
      "when": { "units left": "team 2", "at most": 1 },
      "do": { "alarm": "on" }
    },
    "either": {
      "when": { "any of": [{ "time": "50:00" }, { "not": { "units left": ["prey"], "at most": 0 } }] },
      "do": { "reveal": [120, 120], "within": 80 }
    },
    "either in either": {
      "when": {
        "any of": [{ "time": "0:02" }, { "any of": [{ "time": "50:00" }, { "destroyed": "hill" }] }]
      },
      "do": { "voice": "objective complete", "to": "team 1" }
    },
    "given": { "when": { "captured": "hill" }, "do": { "destroy": "hill" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }, { "do": "capture buildings", "targets": ["hill"], "primary": false }],
    "team 2": [{ "do": "destroy all enemies", "primary": false }, { "do": "destroy units", "targets": ["taker"] }]
  }
}
)";
    /// <summary>
    /// What the match above hasn't: the time left, how an objective stands, chance, a building that may be captured only
    /// later, a gate opened and let go; and what a player is shown and told.
    /// </summary>
    constexpr std::string_view Shown = R"({
  "format": 1,
  "kind": "match",
  "title": "Events shown",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "time limit": "5:00",
  "buildings": {
    "locked": { "type": "Processing Plant", "at": [160, 200] },
    "gate": { "type": "Large Gate", "at": [220, 180] }
  },
  "units": {
    "taker": { "type": "Bulldog", "at": [150, 200], "side": "team 1", "orders": { "do": "none" } },
    "foe": { "type": "Harasser", "at": [230, 100], "side": "team 2", "orders": { "do": "none" } }
  },
  "events": {
    "opens": {
      "when": { "time": "0:04" },
      "do": [
        { "say": "The gate is open." }, { "gate": "gate", "is": "open" }, { "capture": "locked", "is": "allowed" },
        { "wait": "0:06" }, { "gate": "gate", "is": "free" }, { "capture": "locked", "is": "refused" }
      ]
    },
    "seen": {
      "when": { "time": "0:05" },
      "do": [
        { "reveal": [150, 100], "within": 80 }, { "marker": 2, "of": "team 1", "at": [230, 100] },
        { "objective": 2, "of": "team 1", "is": "done" }
      ]
    },
    "answer": { "when": { "objective": 2, "of": "team 1", "is": "done" }, "do": { "alarm": "on" } },
    "wrong": { "when": { "objective": 2, "of": "team 1", "is": "failed" }, "do": { "alarm": "off" } },
    "dice": {
      "when": { "near": "locked", "within": 200, "who": ["taker"] },
      "only if": { "chance": 99 },
      "do": { "voice": "objective complete" }
    },
    "late": { "when": { "time left": "4:45" }, "do": { "alarm": "off" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }, { "do": "decided by events", "primary": false }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    /// <summary>
    /// Units whose events give them other orders: one with nothing to do, one asleep till later, one shut down in ambush,
    /// one going round and round, and one sent off again each time it is back.
    /// </summary>
    constexpr std::string_view Told = R"({
  "format": 1,
  "kind": "match",
  "title": "Events' orders",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "porter": { "type": "Bulldog", "at": [140, 120], "side": "team 1", "orders": { "do": "none" } },
    "sleeper": {
      "type": "Bulldog", "at": [100, 165], "side": "team 1", "comes in at": "asleep",
      "orders": { "do": "go to", "path": [[100, 185]], "speed": "run" }
    },
    "lurker": { "type": "Bulldog", "at": [250, 195], "side": "team 1", "orders": { "do": "ambush" } },
    "looper": {
      "type": "Bulldog", "at": [140, 215], "side": "team 1",
      "orders": [
        { "do": "go to", "path": [[150, 215]], "speed": "run" },
        { "do": "go to", "path": [[140, 215]], "speed": "run" },
        { "do": "start over" }
      ]
    },
    "runner": { "type": "Harasser", "at": [230, 120], "side": "team 1", "orders": { "do": "none" } }
  },
  "events": {
    "early": {
      "when": { "time": "0:03" },
      "do": [
        { "orders": { "do": "go to", "path": [[115, 165]], "speed": "run" }, "for": "sleeper" },
        { "wait": "0:04" }, { "wake": "sleeper" }
      ]
    },
    "move": {
      "when": { "time": "0:05" },
      "do": [
        {
          "orders": [
            { "do": "go to", "path": [[150, 120]], "speed": "run" }, { "do": "go to", "path": [[150, 135]], "speed": "run" }
          ],
          "for": "porter"
        },
        { "orders": { "do": "go to", "path": [[250, 210]], "speed": "run" }, "for": "lurker" }
      ]
    },
    "turn": {
      "when": { "time": "0:35" },
      "do": [
        {
          "orders": [
            { "do": "go to", "path": [[140, 235]], "speed": "run" }, { "do": "go to", "path": [[155, 235]], "speed": "run" },
            { "do": "start over" }
          ],
          "for": "looper"
        },
        { "orders": { "do": "go to", "path": [[135, 135]], "speed": "run" }, "for": ["porter"] }
      ]
    },
    "laps": {
      "when": { "near": [230, 120], "within": 40, "who": ["runner"] },
      "again": true,
      "do": {
        "orders": [
          { "do": "go to", "path": [[230, 140]], "speed": "run" }, { "do": "go to", "path": [[230, 120]], "speed": "run" }
        ],
        "for": "runner"
      }
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    /// <summary>
    /// What an event does and what another, or an objective, then asks about it: a capture whose building can't be taken
    /// again, a gate's damage, a unit's arrival, a force that has yet to come, and an objective that waits for the one
    /// above it.
    /// </summary>
    constexpr std::string_view Agreed = R"({
  "format": 1,
  "kind": "match",
  "title": "Events agreed",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [160, 200], "side": "team 2" },
    "shut": { "type": "Processing Plant", "at": [110, 230] },
    "mill": { "type": "Processing Plant", "at": [160, 250] },
    "gate": { "type": "Large Gate", "at": [220, 180] }
  },
  "units": {
    "taker": { "type": "Bulldog", "at": [150, 200], "side": "team 1", "orders": { "do": "none" } },
    "late": { "type": "Bulldog", "at": [100, 185], "side": "team 1", "comes in at": "0:06", "orders": { "do": "none" } },
    "reserve": { "type": "Bulldog", "at": [250, 100], "side": "team 2", "comes in at": "never", "orders": { "do": "none" } }
  },
  "events": {
    "taken": { "when": { "captured": "plant" }, "do": { "capture": "plant", "is": "refused" } },
    "shut taken": { "when": { "captured": "shut" }, "do": { "alarm": "on" } },
    "opened": { "when": { "time": "0:08" }, "do": { "capture": "shut", "is": "allowed" } },
    "arrives": {
      "when": { "time": "0:06" }, "only if": { "near": [100, 185], "within": 100, "who": ["late"] },
      "do": { "voice": "objective complete" }
    },
    "no reserve": { "when": { "units left": ["reserve"], "at most": 0 }, "do": { "voice": "objective complete" } },
    "both left": { "when": { "units left": ["taker", "late"], "at most": 1 }, "do": { "voice": "objective complete" } },
    "all there": {
      "when": { "near": [160, 250], "within": 50, "who": "team 2", "at least": "all" },
      "do": { "voice": "objective complete" }
    },
    "hits": {
      "when": { "time": "0:03" },
      "do": [{ "damage": ["gate", "mill"], "to": 29 }, { "wait": "0:04" }, { "destroy": "gate" }]
    },
    "gate hit": { "when": { "damaged": "gate", "to": 29 }, "do": { "voice": "objective complete" } },
    "gate worse": { "when": { "damaged": "gate", "to": 60 }, "do": { "voice": "objective complete" } },
    "gate gone": { "when": { "destroyed": "gate" }, "do": { "voice": "objective complete" } },
    "mill hit": { "when": { "damaged": "mill", "to": 29 }, "do": { "voice": "objective complete" } },
    "early": { "when": { "time": "0:02" }, "do": { "objective": 2, "of": "team 2", "is": "done" } },
    "flips": {
      "when": [
        { "time": "0:12" },
        { "any of": [{ "not": { "objective": 1, "of": "team 2", "is": "failed" } }, { "time": "0:13" }] }
      ],
      "again": true,
      "do": { "voice": "objective complete" }
    },
    "first lost": { "when": { "time": "0:12" }, "do": { "objective": 1, "of": "team 2", "is": "failed" } }
  },
  "objectives": {
    "team 1": [
      { "do": "capture buildings", "targets": ["plant"] },
      { "do": "capture buildings", "targets": ["shut"], "primary": false }
    ],
    "team 2": [{ "do": "decided by events", "primary": false }, { "do": "decided by events", "complete previous": true }]
  }
}
)";
    /// <summary>
    /// A building an event lets nobody capture while a unit is on its way to it, and one the events leave alone.
    /// </summary>
    constexpr std::string_view Refused = R"({
  "format": 1,
  "kind": "match",
  "title": "Events refused",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "plant": { "type": "Processing Plant", "at": [160, 200] },
    "mill": { "type": "Processing Plant", "at": [130, 225] }
  },
  "units": {
    "taker": { "type": "Bulldog", "at": [120, 200], "side": "team 1", "orders": { "do": "none" } },
    "foe": { "type": "Harasser", "at": [230, 100], "side": "team 2", "orders": { "do": "none" } }
  },
  "events": { "shut": { "when": { "time": "0:05" }, "do": { "capture": "plant", "is": "refused" } } },
  "objectives": {
    "team 1": [
      { "do": "destroy all enemies" }, { "do": "capture buildings", "targets": ["mill"], "primary": false }
    ],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    /// <summary>
    /// When an event is judged, and what is so then: a success that waits for the objective above it, given at once or by
    /// its deadline; an "only if" as the "when" is true again; a unit that withdrew; and a side without units.
    /// </summary>
    constexpr std::string_view Judged = R"({
  "format": 1,
  "kind": "match",
  "title": "Events judged",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "guarded": { "type": "Processing Plant", "at": [160, 250] }
  },
  "units": {
    "visitor": { "type": "Bulldog", "at": [150, 120], "side": "team 1", "orders": { "do": "none" } },
    "leaver": { "type": "Bulldog", "at": [60, 165], "side": "team 2", "orders": { "do": "withdraw" } },
    "keeper": { "type": "Bulldog", "at": [100, 185], "side": "team 2", "orders": { "do": "none" } }
  },
  "events": {
    "early": {
      "when": { "time": "0:02" },
      "do": [{ "objective": 2, "of": "team 1", "is": "done" }, { "objective": 3, "of": "team 2", "is": "done" }]
    },
    "first": { "when": { "time": "0:03" }, "do": { "objective": 1, "of": "team 2", "is": "done" } },
    "second": { "when": { "time": "0:06" }, "do": { "objective": 2, "of": "team 2", "is": "done" } },
    "with it": {
      "when": { "time": "0:06" },
      "only if": [{ "objective": 2, "of": "team 2", "is": "done" }, { "objective": 3, "of": "team 2", "is": "done" }],
      "do": { "voice": "objective complete" }
    },
    "visit": {
      "when": { "near": [110, 230], "within": 50, "who": ["visitor"] },
      "only if": { "time": "0:10" },
      "do": { "voice": "objective complete" }
    },
    "call": {
      "when": { "near": [60, 230], "within": 50, "who": ["visitor"] },
      "only if": { "time": "0:15" },
      "do": { "voice": "objective complete" }
    },
    "gone": { "when": { "units left": ["leaver"], "at most": 0 }, "do": { "voice": "objective complete" } },
    "not near": {
      "when": { "not": { "near": [60, 165], "within": 2000, "who": ["leaver"] } },
      "do": { "voice": "objective complete" }
    },
    "nobody": {
      "when": { "near": "guarded", "within": 100, "who": "third side", "at least": "all" },
      "do": { "voice": "objective complete" }
    }
  },
  "objectives": {
    "team 1": [
      { "do": "guard buildings", "targets": ["guarded"], "time limit": 1 },
      { "do": "decided by events", "complete previous": true, "time limit": 1 }
    ],
    "team 2": [
      { "do": "decided by events", "primary": false },
      { "do": "decided by events", "primary": false, "complete previous": true },
      { "do": "decided by events", "primary": false, "complete previous": true },
      { "do": "decided by events" }
    ]
  }
}
)";
    // The events' places in the mission.
    constexpr size_t FirstLight = 0;
    constexpr size_t Taken = 1;
    constexpr size_t Hurt = 2;
    constexpr size_t Fell = 3;
    constexpr size_t Stopped = 4;
    constexpr size_t Passes = 5;
    constexpr size_t Thinned = 6;
    constexpr size_t Either = 7;
    constexpr size_t EitherInEither = 8;
    constexpr size_t Given = 9;

    /// <summary>What the mission's script counts of its event <paramref name="place"/>.</summary>
    int32_t CountOf(size_t place, std::string_view count)
    {
        const std::optional<int32_t> value =
            Scenario()->ScenarioBrain->StaticInteger(MCEventsScript::VariableOf(place, count));
        REQUIRE(value.has_value());
        return *value;
    }

    /// <summary>How many times each of the mission's events has happened, in its order.</summary>
    std::string Happened(size_t events = Either + 1)
    {
        std::string times;

        for (size_t place = 0; place < events; place++)
        {
            times += std::to_string(CountOf(place, MCEventCount::Times));
        }

        return times;
    }

    constexpr std::string_view Struck = R"({
  "format": 1,
  "kind": "match",
  "title": "Struck",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "shed": { "type": "Farmhouse", "at": [150, 110] },
    "barn": { "type": "Processing Plant", "at": [200, 150] },
    "apart": { "type": "Processing Plant", "at": [200, 230] }
  },
  "events": {
    "storm": {
      "when": { "time": "0:02" },
      "do": [{ "strike": "shed" }, { "earthquake": "barn", "within": 200, "strength": 80 }, { "alarm": "on" }]
    },
    "after it": {
      "when": { "after": "storm", "seconds": 9 }, "do": [{ "say": "It is over." }, { "capture": "apart", "is": "refused" }]
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }], "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
}

/// <summary>
/// Each event happens the moment its "when" becomes true, once, in the order written, and does its things then or after
/// their waits; one whose "only if" isn't so then doesn't, and says why.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's events happen when they should and do what they say")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = Start(Watched);
    // The game's own marks (MCAblRoutineKey::SetObjectActive, ObjectCreate).
    const auto isAwake = [&played](std::string_view name) { return played.Unit(name)->GetAwake() != 0; };
    const auto isThere = [&played](std::string_view name) { return played.Unit(name)->GetExists() != 0; };
    CHECK_EQ(Happened(), "00000001");
    // A building that only events take has the side its text gives it, here and in the text the save wrote.
    CHECK_EQ(played.Building("depot")->GetAlignment(), played.Unit("prey")->GetAlignment());
    CHECK(Written("zzorders.mission.json").contains(R"("at": [160, 200], "side": "team 2")"));

    // Back and forth, the walker comes near its turn now and then.
    int32_t came = 0;
    bool wasNear = false;
    const auto play = [&](int32_t seconds)
    {
        constexpr float NearMeters = 60.0f;

        for (int32_t frame = 0; frame < seconds * FramesPerSecond; frame++)
        {
            MCTestGame::RunFrame(1.0f / static_cast<float>(FramesPerSecond));
            const Place at = played.At("walker");
            const bool isNear = std::hypot(at.Col - 230.0f, at.Row - 118.0f) * MetersPerCell() <= NearMeters;
            came += isNear && !wasNear ? 1 : 0;
            wasNear = isNear;
        }
    };

    CHECK(!isAwake("sleeper"));
    CHECK(!isThere("late"));

    play(3);
    // The one that is true among them, whatever those after it say.
    CHECK_EQ(CountOf(EitherInEither, MCEventCount::Times), 1);
    // Its time came with nothing captured: it doesn't happen, and the first of its "only if" is why.
    CHECK_EQ(CountOf(Stopped, MCEventCount::Stops), 1);
    CHECK_EQ(CountOf(Stopped, MCEventCount::Why), 1);

    play(3);
    CHECK_EQ(CountOf(FirstLight, MCEventCount::Times), 1);
    CHECK(isAwake("sleeper"));
    CHECK(!isThere("late"));
    play(5);
    CHECK(isThere("late"));

    Capture(played, "taker", "depot");
    play(20);
    CHECK(played.Building("depot")->IsCaptured() != 0);
    CHECK_EQ(CountOf(Taken, MCEventCount::Times), 1);
    // Given to a side by an event, it wasn't captured.
    CHECK_EQ(played.Building("hill")->GetAlignment(), played.Unit("taker")->GetAlignment());
    CHECK_EQ(CountOf(Given, MCEventCount::Times), 0);
    CHECK_EQ(CountOf(Hurt, MCEventCount::Times), 1);
    CHECK(played.Building("old")->IsDestroyed() != 0);
    CHECK(played.Building("plant")->IsDestroyed() == 0);
    CHECK_EQ(CountOf(Fell, MCEventCount::Times), 1);
    CHECK_EQ(Stand(), ".WL.");
    CHECK(std::static_pointer_cast<MCGate>(played.Building("gate"))->LockedClosed);
    CHECK(played.IsAt("sleeper", 115.0f, 165.0f));

    // It stays true, and happens no more; nor does the one that was stopped, now that the depot is taken.
    play(20);
    CHECK_EQ(CountOf(FirstLight, MCEventCount::Times), 1);
    CHECK_EQ(CountOf(Stopped, MCEventCount::Times), 0);
    CHECK(played.Building("hill")->IsDestroyed() == 0);
    // Back and forth: once each time it comes there.
    CHECK(came > 1);
    CHECK_EQ(CountOf(Passes, MCEventCount::Times), came);

    CHECK_EQ(CountOf(Thinned, MCEventCount::Times), 0);
    Destroy(played.Unit("prey"));
    play(2);
    CHECK_EQ(CountOf(Thinned, MCEventCount::Times), 1);
}

/// <summary>A turret control's turrets have its side, whether an event gives it to a side or a unit captures it.</summary>
TEST_CASE_ISOLATED("game: a turret control's turrets go to the side it goes to, by an event and by a capture")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = Start(R"({
  "format": 1,
  "kind": "match",
  "title": "Turrets",
  "description": "Two controls, each with a turret.",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "buildings": {
    "given": { "type": "Turret Control", "at": [160, 250], "side": "third side", "controls": ["given turret"] },
    "given turret": { "type": "Laser Turret", "at": [220, 250] },
    "won": { "type": "Turret Control", "at": [160, 200], "side": "third side", "controls": ["won turret"] },
    "won turret": { "type": "Laser Turret", "at": [260, 200] }
  },
  "units": {
    "taker": { "type": "Bulldog", "at": [150, 200], "side": "team 1", "orders": { "do": "none" } }
  },
  "events": {
    "gift": { "when": { "time": "0:03" }, "do": { "side": "given", "is": "team 1" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies", "description": "Win" }],
    "team 2": [{ "do": "destroy all enemies", "description": "Win" }]
  }
})");
    const int32_t team1 = played.Unit("taker")->GetAlignment();
    const auto sideOf = [&played](std::string_view name) { return played.Building(name)->GetAlignment(); };

    for (const std::string_view name : {"given", "given turret", "won", "won turret"})
    {
        CHECK(sideOf(name) != team1);
    }

    Play(4);
    CHECK_EQ(sideOf("given"), team1);
    CHECK_EQ(sideOf("given turret"), team1);
    CHECK(sideOf("won turret") != team1);

    Capture(played, "taker", "won");
    Play(20);
    CHECK_EQ(sideOf("won"), team1);
    CHECK_EQ(sideOf("won turret"), team1);
}

/// <summary>
/// The conditions and actions the mission above hasn't: by the clock's other end and an objective, and what a player is
/// told, shown and let do.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's events tell, show and allow a player what they say")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr size_t Events = 6;
    constexpr size_t Dice = 4;
    const PlayedMission played = Start(Shown);
    const std::shared_ptr<MCGameObject> locked = played.Building("locked");
    const auto gate = std::static_pointer_cast<MCGate>(played.Building("gate"));
    // The tile of cell [150, 100], which no unit of the preview's side sees.
    const auto isRevealed = [] { return Terrain()->HomeVisibleBits().GetFlag(100 / 3, 150 / 3); };

    CHECK(locked->IsCaptureable() == 0);
    // A preview shows all of its map as it starts, and hides none of it again.
    Terrain()->HomeVisibleBits().ResetAll(false);
    CHECK(!isRevealed());
    CHECK_EQ(CountOf(Dice, MCEventCount::Times) + CountOf(Dice, MCEventCount::Stops), 1);

    Play(5);
    CHECK(gate->BlownOpen);
    CHECK(locked->IsCaptureable() != 0);
    // A preview is played alone: its lines are over the battlefield.
    REQUIRE(MCBattleNotice::Made() != nullptr);
    CHECK_EQ(MCBattleNotice::Made()->Words(), "The gate is open.");
    CHECK(isRevealed());
    CHECK_EQ(Stand(), ".W.");
    constexpr size_t Marked = 1;
    const std::array<float, 3> marker = Scenario()->Objectives[Marked].Position;
    const Place foe = played.At("foe");
    CHECK(std::hypot((marker[0] + played.HalfSize) / CellSize - foe.Col,
                     (played.HalfSize - marker[1]) / CellSize - foe.Row) < 2.0f);
    CHECK_EQ(Happened(Events).substr(0, Dice), "1110");

    Play(6);
    CHECK(!gate->BlownOpen);
    CHECK(!gate->LockedClosed);
    CHECK(locked->IsCaptureable() == 0);
    CHECK_EQ(Happened(Events).back(), '0');
    Play(5);
    CHECK_EQ(Happened(Events).back(), '1');
}

/// <summary>
/// What an event does holds for what is asked next: of a building by its objective, of a gate or a building it damaged by
/// another event, and of a unit that comes in at the moment it asks; and one that hasn't come in is neither left nor near.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's events, its objectives and its units coming in agree on what happened")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    enum Event : size_t
    {
        TakenIt,
        ShutTaken,
        Opened,
        Arrives,
        NoReserve,
        BothLeft,
        AllThere,
        Hits,
        GateHit,
        GateWorse,
        GateGone,
        MillHit,
        Early,
        Flips,
    };

    const PlayedMission played = Start(Agreed);
    const auto times = [](size_t event) { return CountOf(event, MCEventCount::Times); };
    const std::shared_ptr<MCGameObject> gate = played.Building("gate");
    static_cast<MCGateType&>(*gate->GetObjectType()).DmgLevel = 100;

    // One that has yet to come in isn't left, nor is a force of such units near a place.
    CHECK_EQ(times(NoReserve), 1);
    CHECK_EQ(times(BothLeft), 1);
    CHECK_EQ(times(AllThere), 0);
    // Its objective doesn't open what an event opens later.
    CHECK(played.Building("plant")->IsCaptureable() != 0);
    CHECK(played.Building("shut")->IsCaptureable() == 0);

    Capture(played, "taker", "plant");
    Play(4);
    CHECK_EQ(times(Hits), 1);
    // In whole points, as a gate's is read, and no more of them than the percentage takes.
    CHECK_EQ(gate->GetDamage(), 29.0f);
    CHECK(gate->IsDestroyed() == 0);
    CHECK_EQ(times(GateHit), 1);
    CHECK_EQ(times(GateWorse), 0);
    CHECK_EQ(times(GateGone), 0);
    CHECK_EQ(times(MillHit), 1);
    // An event's success waits for the objective above, as any other does.
    CHECK_EQ(times(Early), 1);
    CHECK_EQ(Stand().substr(2), "..");

    Play(5);
    CHECK(gate->IsDestroyed() != 0);
    CHECK_EQ(times(GateWorse), 1);
    CHECK_EQ(times(GateGone), 1);
    CHECK_EQ(times(Arrives), 1);
    CHECK_EQ(CountOf(Arrives, MCEventCount::Stops), 0);
    CHECK_EQ(times(Opened), 1);
    CHECK(played.Building("shut")->IsCaptureable() != 0);

    // Untrue for less than a second and true again, it happens again.
    Play(6);
    CHECK_EQ(times(Flips), 2);
    CHECK_EQ(Stand().substr(2), "LW");

    Play(10);
    CHECK_EQ(times(TakenIt), 1);
    CHECK(played.Building("plant")->IsCaptured() != 0);
    CHECK(played.Building("plant")->IsCaptureable() == 0);
    CHECK_EQ(Stand().front(), 'W');
}

/// <summary>
/// A unit on its way to capture what an event then lets nobody capture walks up to it, its order is over there, and what
/// was queued after it runs. What any other script closes, as 1998's match maps do their artillery crates, it may open
/// again: the unit waits there for that, and takes it.
/// </summary>
TEST_CASE_ISOLATED("game: an event's refusal ends a capture on its way, and another script's holds it as in 1998")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    // The most a walk here takes, and long past it.
    constexpr int32_t WalkSeconds = 60;
    const PlayedMission played = Start(Refused);
    const std::shared_ptr<MCMover> taker = played.Unit("taker");
    const std::shared_ptr<MCGameObject> plant = played.Building("plant");
    const std::shared_ptr<MCGameObject> mill = played.Building("mill");
    const auto captures = [&taker] { return taker->GetPilot()->CurTacOrder.Code == MCTacticalOrderCode::Capture; };

    const auto playUntil = [](int32_t most, const auto& isSo)
    {
        for (int32_t second = 0; second < most && !isSo(); second++)
        {
            Play(1);
        }

        return isSo();
    };

    const Place home = played.At("taker");
    MCTacticalOrder back;
    back.Reset(MCOrderOrigin::Player, MCTacticalOrderCode::MoveToPoint, 0);
    back.SetWayPoint(0, taker->GetPosition());
    back.MoveParams.Wait = 0;
    CHECK(plant->IsCaptureable() != 0);
    Capture(played, "taker", "plant");
    REQUIRE_EQ(taker->HandleTacticalOrder(back, 1, 1), 0);
    Play(6);
    CHECK_EQ(Happened(1), "1");
    CHECK(plant->IsCaptureable() == 0);
    CHECK(captures());
    CHECK(playUntil(WalkSeconds, [&captures] { return !captures(); }));
    CHECK(!played.IsAt("taker", home.Col, home.Row));
    CHECK(plant->IsCaptured() == 0);
    CHECK(playUntil(WalkSeconds, [&] { return played.IsAt("taker", home.Col, home.Row); }));

    const auto setCaptureable = [&played](int32_t isOn)
    { MCAblEffects::Make({.Routine = MCAblRoutineKey::SetCaptureable, .Integers = {played.Parts.at("mill"), isOn}}); };

    Capture(played, "taker", "mill");
    Play(2);
    CHECK(captures());
    setCaptureable(0);
    CHECK(!playUntil(WalkSeconds, [&captures] { return !captures(); }));
    CHECK(mill->IsCaptured() == 0);
    setCaptureable(1);
    CHECK(playUntil(WalkSeconds, [&mill] { return mill->IsCaptured() != 0; }));
}

/// <summary>
/// An event is judged the moment its "when" is true, by what is so then: a success before it counts at once if the
/// objective above is decided, and by that objective's deadline if it isn't; and a unit that withdrew is neither left nor
/// near.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's events are judged the moment they come, and a success that waited counts in time")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    enum Event : size_t
    {
        Early,
        First,
        Second,
        WithIt,
        Visit,
        Call,
        Gone,
        NotNear,
        Nobody,
    };

    const PlayedMission played = Start(Judged);
    const auto times = [](size_t event) { return CountOf(event, MCEventCount::Times); };
    const auto playUntil = [](float second)
    {
        while (ScenarioTime < second)
        {
            MCTestGame::RunFrame(1.0f / static_cast<float>(FramesPerSecond));
        }
    };

    const auto putVisitor = [&played](float col, float row)
    {
        const std::shared_ptr<MCMover> visitor = played.Unit("visitor");
        MCVector3D place = visitor->Position;
        place.X = col * CellSize - played.HalfSize;
        place.Y = played.HalfSize - row * CellSize;
        visitor->SetPosition(place);
    };

    CHECK_EQ(times(Gone), 0);
    CHECK_EQ(times(NotNear), 0);
    // A side without units is near no place.
    CHECK_EQ(times(Nobody), 0);

    playUntil(5.5f);
    CHECK_EQ(Stand(), "..W...");

    // The second objective's success, and the third's that waited for it, are so for the event after theirs.
    playUntil(7.0f);
    CHECK_EQ(Stand(), "..WWW.");
    CHECK_EQ(times(WithIt), 1);

    // Both times it came before its time: it stays there past it, and the event doesn't happen till it comes again.
    playUntil(9.4f);
    putVisitor(110.0f, 230.0f);
    playUntil(9.6f);
    CHECK_EQ(CountOf(Visit, MCEventCount::Stops), 1);
    putVisitor(150.0f, 120.0f);
    playUntil(9.8f);
    putVisitor(110.0f, 230.0f);
    playUntil(12.0f);
    CHECK_EQ(CountOf(Visit, MCEventCount::Stops), 2);
    CHECK_EQ(times(Visit), 0);
    putVisitor(150.0f, 120.0f);
    playUntil(12.4f);
    putVisitor(110.0f, 230.0f);
    playUntil(13.0f);
    CHECK_EQ(times(Visit), 1);

    // Before its time, then in time, but gone again within the second an event rests after it was judged: it happens.
    playUntil(14.6f);
    putVisitor(60.0f, 230.0f);
    playUntil(14.8f);
    CHECK_EQ(CountOf(Call, MCEventCount::Stops), 1);
    putVisitor(150.0f, 120.0f);
    playUntil(15.1f);
    putVisitor(60.0f, 230.0f);
    playUntil(15.4f);
    putVisitor(150.0f, 120.0f);
    playUntil(16.5f);
    CHECK_EQ(times(Call), 1);
    CHECK_EQ(CountOf(Call, MCEventCount::Stops), 1);

    playUntil(19.0f);
    CHECK(played.Unit("leaver")->HasWithdrawn());
    CHECK_EQ(times(Gone), 1);
    CHECK_EQ(times(NotNear), 1);
    CHECK_EQ(times(Nobody), 0);

    // The first objective is won as its time ends, and the second, whose own ends too, with it: that wins team 1 the
    // match, and team 2 loses what it has left.
    CHECK_EQ(Stand(), "..WWW.");
    playUntil(61.0f);
    CHECK_EQ(Stand(), "WWWWWL");

    // In a match the host alone gives a success that waited, by a message: what every game runs gives none.
    const std::string script = Written("zzorders.ABL");
    const size_t host = script.find("// SERVER CODE");
    // The last before it: the mission's title is a comment too.
    const size_t events = script.rfind("// Events", host);
    REQUIRE(events < host);
    CHECK(!script.substr(events, host - events).contains("setObjectiveStatus("));
}

/// <summary>
/// An event's orders take the place of those a unit is on, whatever it is doing, each list by itself; one still asleep
/// begins them once it wakes.
/// </summary>
TEST_CASE_ISOLATED("game: a mission's events give units new orders, in place of those they are on")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr size_t Laps = 3;
    // The scripts' OBJECT_STATUS_SHUTDOWN.
    constexpr int32_t ShutDown = 5;
    const PlayedMission played = Start(Told);
    // The runner's laps go on by themselves meanwhile.
    Play(4);
    CHECK(played.IsAt("porter", 140.0f, 120.0f));
    CHECK_EQ(played.Unit("lurker")->Status, ShutDown);
    CHECK(played.IsAt("sleeper", 100.0f, 165.0f));

    Play(26);
    CHECK(played.IsAt("sleeper", 115.0f, 165.0f));
    CHECK(played.Unit("lurker")->Status != ShutDown);
    CHECK(played.IsAt("lurker", 250.0f, 210.0f));
    // Its first list is done, and it doesn't go on to the one a later event has for it.
    CHECK(played.IsAt("porter", 150.0f, 135.0f));
    const auto isOnRow = [&played](float row) { return std::fabs(played.At("looper").Row - row) < 5.0f; };
    CHECK(isOnRow(215.0f));

    Play(25);
    CHECK(played.IsAt("porter", 135.0f, 135.0f));
    // Round and round its new places, its list's first after its last.
    CHECK(isOnRow(235.0f));
    CHECK(GoesThereAndBack(played, "looper", {.Col = 155.0f, .Row = 235.0f}, {.Col = 140.0f, .Row = 235.0f}, 30));
    CHECK(isOnRow(235.0f));

    // The same orders given again are done again: it's away and back before the event can happen another time.
    const int32_t laps = CountOf(Laps, MCEventCount::Times);
    CHECK(laps >= 2);
    Play(40);
    CHECK(CountOf(Laps, MCEventCount::Times) > laps);

    // What an order an event gives says is checked on the map as a unit's own is.
    CHECK_EQ(MistakesOf(With(Told, "[[250, 210]]", "[[400, 210]]")),
             "40: move: [400, 210] is off the map, which has 357 columns and 357 rows\n");
}

/// <summary>
/// A unit an event gives the way it is on, to run now, goes on from where it is, with its target: it stops and starts over
/// only for another way.
/// </summary>
TEST_CASE_ISOLATED("game: a unit an event gives the way it is on goes on from where it is")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    constexpr std::string_view Ways = R"({
  "format": 1,
  "kind": "match",
  "title": "The same way",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "walker": {
      "type": "Bulldog", "at": [140, 120], "side": "team 1",
      "orders": { "do": "go to", "path": [[150, 120], [165, 120], [165, 140]] }
    },
    "looper": {
      "type": "Bulldog", "at": [140, 215], "side": "team 1",
      "orders": { "do": "patrol loop", "path": [[150, 215], [165, 215], [165, 235]] }
    },
    "other": {
      "type": "Bulldog", "at": [140, 235], "side": "team 1",
      "orders": { "do": "go to", "path": [[150, 235], [165, 235], [165, 255]] }
    }
  },
  "events": {
    "hurry": {
      "when": { "near": [165, 120], "within": 60, "who": ["walker"] },
      "do": { "orders": { "do": "go to", "path": [[150, 120], [165, 120], [165, 140]], "speed": "run" }, "for": "walker" }
    },
    "hurry too": {
      "when": { "near": [165, 215], "within": 60, "who": ["looper"] },
      "do": [
        {
          "orders": { "do": "patrol loop", "path": [[150, 215], [165, 215], [165, 235]], "speed": "run" }, "for": "looper"
        },
        { "orders": { "do": "go to", "path": [[150, 235], [165, 235]], "speed": "run" }, "for": "other" }
      ]
    }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    const PlayedMission played = Start(Ways);
    // How far back towards the first place of its way each was seen going once it had its orders, in cells.
    struct Seen
    {
        size_t Event;
        std::string_view Unit;
        float Furthest = 0.0f;
        float Back = 0.0f;
    };

    std::array<Seen, 3> units = {
        {{.Event = 0, .Unit = "walker"}, {.Event = 1, .Unit = "looper"}, {.Event = 1, .Unit = "other"}}};

    for (int32_t second = 0; second < 40; second++)
    {
        Play(1);

        for (Seen& unit : units)
        {
            const Place at = played.At(unit.Unit);

            // Until it has turned off towards the last place, the column says how far along it is.
            if (CountOf(unit.Event, MCEventCount::Times) > 0 && unit.Furthest < 164.0f)
            {
                unit.Furthest = (std::max)(unit.Furthest, at.Col);
                unit.Back = (std::max)(unit.Back, unit.Furthest - at.Col);
            }
        }
    }

    CHECK_EQ(CountOf(0, MCEventCount::Times), 1);
    CHECK_EQ(CountOf(1, MCEventCount::Times), 1);
    CHECK(units[0].Back < 1.0f);
    CHECK(units[1].Back < 1.0f);
    CHECK(units[0].Furthest >= 164.0f);
    CHECK(units[1].Furthest >= 164.0f);
    // Given another way, it does begin with its first place.
    CHECK(units[2].Back > 1.0f);
    CHECK(played.IsAt("walker", 165.0f, 140.0f));
    const std::string script = Written("Warriors/zzordersOrders.abl");
    CHECK(!script.contains("{"));

    // One is on the way that an event gives it already only when it can come again.
    const auto goesOn = [](std::string_view text)
    {
        const PlayedMission given = GiveMap(text);
        const std::string orders = Written("Warriors/zzordersOrders.abl");
        constexpr std::string_view GoesOn = "GoOn;";
        int32_t count = 0;

        for (size_t at = orders.find(GoesOn); at != std::string::npos; at = orders.find(GoesOn, at + 1))
        {
            count++;
        }

        return count;
    };

    const std::string elsewhere = With(Ways, "[165, 140]", "[165, 145]");
    const int32_t once = goesOn(elsewhere);
    CHECK_EQ(goesOn(Ways), once + 1);
    CHECK_EQ(goesOn(With(elsewhere, "\"hurry\": {", "\"hurry\": { \"again\": true,")), once + 1);
}

/// <summary>A unit is fighting while it has a target; one that is destroyed is not.</summary>
TEST_CASE_ISOLATED("game: a mission's events know which units are fighting")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = Start(R"({
  "format": 1,
  "kind": "match",
  "title": "Fights",
  "drop zones": { "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] },
  "units": {
    "guard": {
      "type": "Bulldog", "at": [140, 215], "side": "team 1",
      "orders": [{ "do": "none", "until": { "seconds": 5 } }, { "do": "attack" }]
    },
    "idle": { "type": "Bulldog", "at": [250, 100], "side": "team 1", "orders": { "do": "none" } },
    "late": { "type": "Bulldog", "at": [100, 185], "side": "team 1", "comes in at": "never" },
    "foe": { "type": "Bulldog", "at": [146, 215], "side": "team 2", "orders": { "do": "none" } }
  },
  "events": {
    "meets": { "when": { "fighting": "guard" }, "do": { "alarm": "on" } },
    "either": { "when": { "fighting": ["late", "idle", "guard"] }, "do": { "alarm": "on" } },
    "both": { "when": { "fighting": ["idle", "guard"], "at least": "all" }, "do": { "alarm": "on" } },
    "calm": { "when": { "not": { "fighting": "guard" } }, "again": true, "do": { "alarm": "off" } }
  },
  "objectives": {
    "team 1": [{ "do": "destroy all enemies", "primary": false }],
    "team 2": [{ "do": "destroy all enemies", "primary": false }]
  }
}
)");
    Play(3);
    CHECK_EQ(Happened(4), "0001");
    Play(6);
    CHECK_EQ(Happened(4), "1101");
    // It is gone, whatever its last target was.
    Destroy(played.Unit("guard"));
    Play(2);
    CHECK_EQ(Happened(4), "1102");
}

/// <summary>A strike and an earthquake fall where the map maker put them and nowhere else, and are no side's.</summary>
TEST_CASE_ISOLATED("game: a match's events bring a strike and an earthquake")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const PlayedMission played = Start(Struck);
    CHECK(MCEarthquake::MayCome());
    // Only refused, and later: till then it may be taken.
    CHECK(played.Building("apart")->IsCaptureable() != 0);
    Play(3);
    CHECK(MCEarthquake::Shaking() > 0.0f);
    Play(11);
    CHECK(played.Building("shed")->IsDestroyed() != 0);
    CHECK(played.Building("barn")->GetDamage() > 0.0f);
    CHECK_EQ(played.Building("apart")->GetDamage(), 0.0f);
    CHECK_EQ(Happened(2), "11");
    CHECK(played.Building("apart")->IsCaptureable() == 0);
    // Its strike has a number of its own: in a game without the map's own, 1998's would be one of the player's.
    CHECK(Written("zzorders.ABL").contains(std::format("callStrikeEx({}, {}", MCMapStrike::Large, MCMapStrikeTarget)));
    CHECK(!std::ranges::contains(ArtilleryTypeTable, MCMapStrike::Large));
    CHECK(!std::ranges::contains(ArtilleryTypeTable, MCMapStrike::Small));
}

/// <summary>
/// A building only an event gives to the third side makes a match map need what one placed there does: a game that has no
/// third side mustn't play it.
/// </summary>
TEST_CASE_ISOLATED("a match map needs a game that has what its events and its units' orders do")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("editor-play");
    const auto needs = [](std::string_view text)
    {
        const MCMissionReading reading = MCReadMission(text);
        REQUIRE_EQ(LinesOf(reading.Mistakes), "");
        MapDocument document;
        MakeMap(document, reading.Mission);
        putMission(*document.map, reading.Mission);
        return MCMapNeedsOf(static_cast<const MultiMap&>(*document.map).contents());
    };

    constexpr std::string_view Given = R"("side": "hill", "is": "team 1")";
    CHECK_EQ(needs(Watched) & MCMatchFeature::RogueTurrets, 0U);
    CHECK_EQ(needs(With(Watched, Given, R"("side": "hill", "is": "third side")")) & MCMatchFeature::RogueTurrets,
             MCMatchFeature::RogueTurrets);
    CHECK_EQ(needs(Watched) & MCMatchFeature::Disasters, 0U);
    CHECK_EQ(needs(With(Watched, Given, R"("earthquake": "hill")")) & MCMatchFeature::Disasters,
             MCMatchFeature::Disasters);

    // A unit that withdraws, by its own orders or an event's, and a vehicle that is mended; not a 'Mech, nor any other
    // order.
    constexpr std::string_view Own = R"("side": "team 2", "orders": { "do": "none" })";
    CHECK_EQ(needs(Watched) & MCMatchFeature::EditorOrders, 0U);
    CHECK_EQ(needs(With(Watched, Own, R"("side": "team 2", "orders": { "do": "withdraw" })")) &
                 MCMatchFeature::EditorOrders,
             MCMatchFeature::EditorOrders);
    CHECK_EQ(needs(With(Watched, Given, R"("orders": { "do": "withdraw" }, "for": "prey")")) &
                 MCMatchFeature::EditorOrders,
             MCMatchFeature::EditorOrders);
    CHECK_EQ(needs(With(Watched, Given, R"("orders": { "do": "sentry" }, "for": "prey")")) &
                 MCMatchFeature::EditorOrders,
             0U);
    CHECK_EQ(needs(With(Watched, Own, R"("side": "team 2", "repairs at": 50)")) & MCMatchFeature::EditorOrders,
             MCMatchFeature::EditorOrders);
    CHECK_EQ(needs(With(Watched, R"("type": "Sedan")", R"("type": "Mad Cat W", "repairs at": 50)")) &
                 MCMatchFeature::EditorOrders,
             0U);
}

bool MCWavesMap::CanMake()
{
    return MCEditorTestGame::HasEditor();
}

MCWavesMap::MCGiven MCWavesMap::Give()
{
    // The depot beside team 1's drop zones, which nobody can take again; the second wave 12 seconds after the first, with
    // a strike and an earthquake apart from each other. The mill, which only a refusal at the end is about, and the yard,
    // which only an objective is. The second objective is won before the first, which it waits for, and lost by an event
    // as soon as the first is won.
    const std::string mission = std::format(R"({{
  "format": 1,
  "kind": "match",
  "title": "Waves",
  "drop zones": {{ "team 1": [[176, 66], [182, 66], [188, 66]], "team 2": [[170, 290], [176, 290], [182, 290]] }},
  "buildings": {{
    "depot": {{ "type": "Processing Plant", "at": [182, 80] }},
    "mill": {{ "type": "Processing Plant", "at": [200, 80] }},
    "yard": {{ "type": "Processing Plant", "at": [164, 80] }},
    "shed": {{ "type": "Farmhouse", "at": [150, 110] }},
    "barn": {{ "type": "Processing Plant", "at": [200, 150] }}
  }},
  "units": {{
    "first": {{
      "type": "Bulldog", "at": [100, 165], "side": "team 2", "comes in at": "asleep", "orders": {{ "do": "none" }}
    }},
    "second": {{
      "type": "Bulldog", "at": [100, 185], "side": "team 2", "comes in at": "asleep", "orders": {{ "do": "none" }}
    }},
    "walker": {{
      "type": "Bulldog", "at": [100, 205], "side": "team 2", "orders": {{ "do": "go to", "path": [[100, 225]] }}
    }},
    "leaver": {{ "type": "Bulldog", "at": [60, 165], "side": "team 2", "orders": {{ "do": "withdraw" }} }}
  }},
  "events": {{
    "waves": {{
      "when": {{ "captured": "depot", "by": "team 1" }},
      "do": [
        {{ "wake": "first" }}, {{ "say": "{}" }}, {{ "capture": "depot", "is": "refused" }},
        {{ "wait": "0:12" }}, {{ "wake": "second" }}, {{ "say": "{}" }},
        {{ "strike": "shed" }}, {{ "earthquake": "barn", "within": {} }}
      ]
    }},
    "held": {{
      "when": [{{ "captured": "depot", "by": "team 1" }}, {{ "after": "waves", "seconds": 24 }}],
      "do": [{{ "capture": "mill", "is": "refused" }}, {{ "objective": 3, "of": "team 1", "is": "done" }}]
    }},
    "early": {{ "when": {{ "time": "0:01" }}, "do": {{ "objective": 2, "of": "team 1", "is": "done" }} }},
    "undone": {{
      "when": {{ "objective": 1, "of": "team 1", "is": "done" }},
      "do": {{ "objective": 2, "of": "team 1", "is": "failed" }}
    }}
  }},
  "objectives": {{
    "team 1": [
      {{ "do": "capture buildings", "targets": ["depot"], "primary": false }},
      {{ "do": "decided by events", "primary": false, "complete previous": true }},
      {{ "do": "decided by events" }},
      {{ "do": "capture buildings", "targets": ["yard"], "primary": false }}
    ],
    "team 2": [{{ "do": "destroy all enemies" }}]
  }}
}}
)",
                                            FirstLine, SecondLine, QuakeWithin);
    PlayedMission played = GiveMap(mission);
    return {.Files = std::shared_ptr<GivenFiles>(std::move(played.Files)),
            .Depot = played.Parts.at("depot"),
            .Mill = played.Parts.at("mill"),
            .Yard = played.Parts.at("yard"),
            .First = played.Parts.at("first"),
            .Second = played.Parts.at("second"),
            .Leaver = played.Parts.at("leaver"),
            .Shed = played.Parts.at("shed"),
            .Barn = played.Parts.at("barn")};
}
#endif
