#include "stdafx.h"
#include "MCTest.h"

#include "mission/MCBuildingLabels.h"
#include "mission/MCKeptNames.h"
#include "mission/MCMissionEventFields.h"
#include "mission/MCMissionSource.h"
#include "network/MCMapNeeds.h"

#include <array>
#include <format>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    constexpr std::string_view Hold = R"({
  // Hold the pad: the first map written by hand.
  "format": 1,
  "kind": "match",
  "title": "Pad",
  "description": "Take the tower and keep it.",
  "time of day": "night",
  "weather": "light snow",
  "time limit": 20,
  "teams": {
    "team 1": { "resource points": 180000, "drop weight": 600, "small artillery": 2 }
  },
  "third side": { "name": "Garrison", "fights": "alongside team 2" },
  "match options": { "sensors": "off", "most skilled pilot": "veteran" },
  "drop zones": {
    "team 1": [[40, 52], [46, 52], [52, 52]],
    "team 2": [[340, 52], [346, 52], [352, 52]]
  },
  "buildings": {
    "tower": { "type": "Air Control Tower", "at": [207, 305], "side": "third side" },
    "pad gates": { "type": "Gate Control", "at": [198, 311], "controls": ["south gate"] }, // by the ramp
    "south gate": { "type": "Gate", "at": [201, 318] }
  },
  "units": {
    "guard 1": {
      "type": "Mad Cat A", "at": [203, 300], "side": "third side", "facing": "northwest", "pilot": "elite", "color": "gray/blue", "focus fire": true,
      "orders": { "do": "patrol loop", "path": [[203, 300], [210, 296]], "engage": "long", "speed": "run" }
    },
    "breacher": { "type": "Masakari W", "at": [30, 340], "side": "team 2", "comes in at": "3:00", "repairs at": 40,
                  "orders": { "do": "destroy structure", "wall": [102, 69], "delay": 10 } },
    "shadow": { "type": "Bulldog", "at": [31, 341], "side": "team 2", "orders": { "do": "escort", "target": "breacher", "direction": "behind left" } }
  },
  "objectives": {
    "team 1": [
      { "do": "capture buildings", "description": "Capture the tower", "targets": ["tower"], "marker": true },
      { "do": "move to area", "at": [100, 100], "radius": 120, "primary": false, "complete previous": true }
    ],
    "team 2": [{ "do": "destroy all enemies", "description": "Destroy all enemies" }]
  }
}
)";

    /// <summary>A solo mission with a starting force, a shop and a unit with equipment of its own.</summary>
    constexpr std::string_view Raid = R"({
  "format": 1,
  "kind": "solo",
  "title": "Raid",
  "technology base": "clan",
  "force": {
    "units": [
      { "type": "Mad Cat W", "number": 2 },
      { "type": "Commando A", "equipment": { "Laser": 2, "C ER PPC": 1 } }
    ],
    "pilots": ["Hawk", "Siren"],
    "parts": { "Laser": 4, "LR Missile/15": 1 }
  },
  "shop": {
    "starts with": "inner sphere",
    "units": { "Mad Cat W": 2, "Atlas A": "none", "Harasser": "no limit" },
    "parts": { "Laser": 10 },
    "pilots": { "Isis": "none", "Beast": "for sale" }
  },
  "units": {
    "guard 1": {
      "type": "Mad Cat A", "at": [203, 300], "side": "enemy",
      "equipment": { "C ER PPC": 2, "C Sensor - Adv": 1, "Beagle Probe": 0 }
    },
    "bare": { "type": "Bulldog", "at": [31, 341], "side": "enemy", "equipment": {} }
  }
}
)";

    /// <summary>
    /// The mistakes of <paramref name="of"/> with <paramref name="from"/> made <paramref name="to"/>, a line each.
    /// </summary>
    std::string MistakesWith(std::string_view from, std::string_view to, std::string_view of = Hold)
    {
        std::string text(of);
        const size_t at = text.find(from);
        REQUIRE(at != std::string::npos);
        text.replace(at, from.size(), to);
        std::string mistakes;

        for (const MCTextMistake& mistake : MCReadMission(text).Mistakes)
        {
            mistakes += std::format("{}{}: {}", mistakes.empty() ? "" : "\n", mistake.At.Line, mistake.What);
        }

        return mistakes;
    }

    /// <summary>A few things by name, from <paramref name="random"/>, each with one of <paramref name="counts"/>.</summary>
    std::vector<MCNamedCount> AnyCounts(std::mt19937& random, std::span<const int32_t> counts)
    {
        std::vector<MCNamedCount> things;

        for (const std::string_view name : {"Laser", "LR Missile/15", "C ER PPC"})
        {
            if (random() % 2 == 0)
            {
                things.push_back({.Name = std::string(name), .Count = counts[random() % counts.size()]});
            }
        }

        return things;
    }

    /// <summary>A unit's own equipment, none or an empty one among them.</summary>
    std::optional<std::vector<MCNamedCount>> AnyEquipment(std::mt19937& random)
    {
        constexpr std::array<int32_t, 3> Counts = {0, 1, MCForceLimit::Weapons};
        return random() % 2 == 0 ? std::nullopt : std::optional(AnyCounts(random, Counts));
    }

    /// <summary>The events' conditions and actions of any kind, about house 0, unit 0 and an objective, which are there.</summary>
    class AnyEvents
    {
    public:
        /// <summary>A mission's own have <paramref name="trains"/> trains to be about.</summary>
        AnyEvents(std::mt19937& random, bool match, size_t trains) : _random(random), _match(match), _trains(trains) {}

        std::vector<MCMissionEvent> Some()
        {
            std::vector<MCMissionEvent> events;

            for (int32_t i = 1 + Pick(4); i > 0; i--)
            {
                MCMissionEvent event{.Name = std::format("event {}", events.size()), .Again = Pick(2) == 0};
                _isFirst = events.empty();

                for (int32_t each = 1 + Pick(3); each > 0; each--)
                {
                    event.When.push_back(Condition(Deepest, IsWhen::Yes));
                }

                for (int32_t each = Pick(3); each > 0; each--)
                {
                    event.OnlyIf.push_back(Condition(Deepest, IsWhen::No));
                }

                for (int32_t each = 1 + Pick(4); each > 0; each--)
                {
                    event.Do.push_back(Action());
                }

                // Waits and what is heard have no place in one that happens all the while.
                event.Always = !_match && !event.Again && Pick(4) == 0 && !HasChance(event.OnlyIf) &&
                               std::ranges::none_of(event.Do, IsOnce);

                // Nor has salvage in one that happens each time.
                event.Again = event.Again && !std::ranges::contains(event.Do, MCEventAct::Salvage, &MCEventAction::Act);
                events.push_back(event);
            }

            // What the conditions ask for is there.
            if (!_match)
            {
                events.push_back({.Name = "keeps",
                                  .When = {{.Ask = MCEventAsk::Time, .Seconds = 1}},
                                  .Do = {{.Act = MCEventAct::Switch, .Named = Lever},
                                         {.Act = MCEventAct::Counter, .Named = Tally, .Number = 1},
                                         {.Act = MCEventAct::Timer, .Seconds = 1, .Named = Fuse}}});
            }

            return events;
        }

    private:
        enum class IsWhen
        {
            Yes,
            No,
        };

        static constexpr int32_t Deepest = 3;
        static constexpr const char* Lever = "lever";
        static constexpr const char* Tally = "Tally 2";
        static constexpr const char* Fuse = "fuse";

        static bool HasChance(const std::vector<MCEventCondition>& asks)
        {
            return std::ranges::any_of(asks, [](const MCEventCondition& ask)
                                       { return ask.Ask == MCEventAsk::Chance || HasChance(ask.Among); });
        }

        static bool IsOnce(const MCEventAction& act)
        {
            constexpr std::array Once = {MCEventAct::Wait,    MCEventAct::Say,    MCEventAct::Voice,
                                         MCEventAct::Orders,  MCEventAct::Strike, MCEventAct::Earthquake,
                                         MCEventAct::Support, MCEventAct::Salvage};
            return std::ranges::contains(Once, act.Act) || (act.Act == MCEventAct::BringIn && act.IsSilent);
        }

        int32_t Pick(size_t most) { return static_cast<int32_t>(_random() % most); }

        MCMapCell Cell() { return {.Col = Pick(MCMissionLimit::Cells), .Row = Pick(MCMissionLimit::Cells)}; }

        MCEventThing House() { return {.Name = "house 0", .Cell = std::nullopt}; }

        MCEventThing HouseOrCell() { return Pick(2) == 0 ? House() : MCEventThing{.Name = "", .Cell = Cell()}; }

        std::vector<MCEventThing> Things()
        {
            std::vector<MCEventThing> things = {HouseOrCell()};

            if (Pick(2) == 0)
            {
                things.push_back(HouseOrCell());
            }

            return things;
        }

        MCEventCondition Condition(int32_t deep, IsWhen isWhen)
        {
            MCEventCondition ask{.Ask = static_cast<MCEventAsk>(Pick(MCEventWords::Asks.size()))};

            if (_match && MCIsForSolo(ask.Ask))
            {
                return {.Ask = MCEventAsk::Time, .Seconds = 1};
            }

            const auto force = [&]
            {
                if (Pick(2) == 0)
                {
                    ask.Force = Pick(MCEventWords::MatchForces.size());
                }
                else
                {
                    ask.Units = {"unit 0"};
                }
            };

            switch (ask.Ask)
            {
                case MCEventAsk::Time:
                case MCEventAsk::TimeLeft:
                    ask.Seconds = Pick(5000);
                    break;
                case MCEventAsk::Captured:
                {
                    ask.Things = {House()};
                    ask.Force = Pick(2) == 0 ? std::nullopt : std::optional(Pick(MCEventWords::MatchForces.size()));
                    break;
                }
                case MCEventAsk::Destroyed:
                {
                    ask.Things = Things();
                    ask.Number = Pick(2);
                    break;
                }
                case MCEventAsk::Damaged:
                {
                    ask.Things = {HouseOrCell()};
                    ask.Number = 1 + Pick(MCMissionLimit::Percent);
                    break;
                }
                case MCEventAsk::Near:
                {
                    ask.Things = {HouseOrCell()};
                    ask.Within = 1 + Pick(500);
                    ask.Number = Pick(4);
                    force();
                    ask.IsAnyState = !_match && Pick(2) == 0 && (!ask.Force.has_value() || ask.Number == 1);
                    break;
                }
                case MCEventAsk::UnitsLeft:
                {
                    ask.Number = Pick(4);
                    ask.IsAwake = !_match && Pick(2) == 0;
                    force();
                    break;
                }
                case MCEventAsk::Fighting:
                {
                    ask.Number = Pick(2);
                    ask.Units = {"unit 0"};
                    break;
                }
                case MCEventAsk::After:
                {
                    // The first has none before it.
                    if (_isFirst)
                    {
                        return {.Ask = MCEventAsk::Time, .Seconds = 1};
                    }

                    ask.Event = "event 0";
                    ask.Seconds = Pick(90);
                    break;
                }
                case MCEventAsk::Objective:
                {
                    ask.Number = 1;
                    ask.IsDone = Pick(2) == 0;
                    break;
                }
                case MCEventAsk::Chance:
                {
                    if (isWhen == IsWhen::Yes)
                    {
                        return {.Ask = MCEventAsk::Time, .Seconds = 1};
                    }

                    ask.Number = 1 + Pick(99);
                    break;
                }
                case MCEventAsk::Switch:
                {
                    ask.Event = Lever;
                    ask.IsDone = Pick(2) == 0;
                    break;
                }
                case MCEventAsk::Counter:
                {
                    ask.Event = Tally;
                    ask.Number = Pick(9) - 4;
                    ask.Compare = static_cast<MCEventCompare>(Pick(MCEventWords::Compares.size()));
                    break;
                }
                case MCEventAsk::Timer:
                {
                    ask.Event = Fuse;
                    ask.Seconds = Pick(90);
                    break;
                }
                case MCEventAsk::Alarm:
                {
                    ask.IsDone = Pick(2) == 0;
                    ask.Seconds = ask.IsDone ? Pick(90) : 0;
                    break;
                }
                case MCEventAsk::UnitsLost:
                {
                    force();
                    ask.Loss = static_cast<MCUnitLoss>(Pick(MCEventWords::Losses.size()));
                    ask.Number = 1 - (ask.Force.has_value() ? 0 : Pick(2));
                    break;
                }
                case MCEventAsk::Gate:
                {
                    ask.Things = {House()};
                    ask.IsDone = Pick(2) == 0;
                    break;
                }
                case MCEventAsk::AnyOf:
                case MCEventAsk::AllOf:
                case MCEventAsk::Not:
                {
                    if (deep == 0)
                    {
                        return {.Ask = MCEventAsk::Time, .Seconds = 1};
                    }

                    for (int32_t i = ask.Ask == MCEventAsk::Not ? 1 : 1 + Pick(3); i > 0; i--)
                    {
                        ask.Among.push_back(Condition(deep - 1, isWhen));
                    }

                    break;
                }
            }

            return ask;
        }

        MCEventAction Action()
        {
            MCEventAction act{.Act = static_cast<MCEventAct>(Pick(MCEventWords::Acts.size()))};

            if (_match && MCIsForSolo(act.Act))
            {
                return {.Act = MCEventAct::Alarm};
            }

            const auto isSolos = [&] { return !_match && Pick(2) == 0; };
            const auto team = [&] { act.Team = _match ? std::optional(Pick(2)) : std::nullopt; };

            switch (act.Act)
            {
                case MCEventAct::Wait:
                    act.Seconds = 1 + Pick(600);
                    break;
                case MCEventAct::Wake:
                    act.Units = {"sleeper"};
                    break;
                case MCEventAct::BringIn:
                {
                    act.Units = {"reserve"};
                    act.IsSilent = isSolos();
                    break;
                }
                case MCEventAct::Say:
                {
                    act.Line = std::format("Line {}: \"go\" \\", Pick(9));
                    team();
                    break;
                }
                case MCEventAct::Voice:
                {
                    act.Number = Pick(MCEventWords::Voices.size());
                    team();
                    break;
                }
                case MCEventAct::Alarm:
                {
                    act.IsFirst = Pick(2) == 0;
                    act.IsSilent = act.IsFirst && isSolos();
                    break;
                }
                case MCEventAct::Destroy:
                    act.Things = Things();
                    break;
                case MCEventAct::Damage:
                {
                    act.Things = Things();
                    act.Number = 1 + Pick(MCMissionLimit::Percent);
                    break;
                }
                case MCEventAct::Side:
                {
                    act.Things = {House()};
                    act.Side = Pick(_match ? 4 : 3);
                    act.IsSilent = isSolos();
                    break;
                }
                case MCEventAct::Capture:
                {
                    act.Things = {House()};
                    act.IsFirst = Pick(2) == 0;
                    break;
                }
                case MCEventAct::Gate:
                {
                    act.Things = {House()};
                    // A match has none as it is, the last.
                    act.Gate = static_cast<MCGateState>(Pick(MCEventWords::Gates.size() - (_match ? 1 : 0)));
                    break;
                }
                case MCEventAct::Objective:
                {
                    act.Number = 1;
                    act.Team = _match ? std::optional(0) : std::nullopt;
                    act.IsFirst = Pick(2) == 0;
                    act.IsSilent = isSolos();

                    if (!act.IsSilent && isSolos())
                    {
                        act.Spoken = Pick(MCEventLimit::Spoken + 1);
                        act.Music = Pick(MCEventLimit::Music + 1);
                    }

                    break;
                }
                case MCEventAct::Reveal:
                {
                    act.Things = {HouseOrCell()};
                    act.Within = 1 + Pick(900);
                    team();

                    if (isSolos())
                    {
                        act.Team = MCEventForce::Second;
                    }

                    break;
                }
                case MCEventAct::Marker:
                {
                    act.Number = 1;
                    act.Team = _match ? std::optional(0) : std::nullopt;

                    if (const int32_t to = _match ? 0 : Pick(3); to == 0 || (to == 1 && _trains == 0))
                    {
                        act.At = Cell();
                    }
                    else if (to == 1)
                    {
                        act.Train = 1 + Pick(_trains);
                    }
                    else
                    {
                        act.Named = "unit 0";
                    }

                    break;
                }
                case MCEventAct::Strike:
                {
                    act.Things = {HouseOrCell()};
                    act.IsFirst = Pick(2) == 0;

                    if (isSolos())
                    {
                        act.Team = Pick(2) == 0 ? std::optional(MCEventForce::Second) : std::nullopt;
                        const int32_t delay = Pick(MCEventLimit::StrikeDelay + 1);
                        act.Seconds = delay < MCEventLimit::SoonestStrike ? 0 : delay;
                        act.Number = Pick(MCEventLimit::Within + 1);
                    }

                    break;
                }
                case MCEventAct::Earthquake:
                {
                    act.Things = {HouseOrCell()};
                    act.Within = 1 + Pick(MCEventLimit::Within);
                    act.Number = 1 + Pick(MCEventLimit::Strength);
                    break;
                }
                case MCEventAct::TrainSpeed:
                {
                    if (_trains == 0)
                    {
                        return {.Act = MCEventAct::Alarm};
                    }

                    act.Train = 1 + Pick(_trains);
                    act.Number = Pick(MCEventLimit::TrainSpeed + 1);
                    break;
                }
                case MCEventAct::Switch:
                {
                    act.Named = Lever;
                    act.IsFirst = Pick(2) == 0;
                    break;
                }
                case MCEventAct::Counter:
                {
                    act.Named = Tally;
                    act.Change = static_cast<MCCounterChange>(Pick(MCEventWords::Changes.size()));
                    act.Number = act.Change == MCCounterChange::ByChance ? 1 + Pick(9) : 5 - Pick(4);
                    break;
                }
                case MCEventAct::Timer:
                {
                    act.Named = Fuse;
                    act.Seconds = 1 + Pick(600);
                    break;
                }
                case MCEventAct::Power:
                {
                    act.Things = Things();
                    act.IsFirst = Pick(2) == 0;
                    break;
                }
                case MCEventAct::Animation:
                {
                    act.Things = {House()};
                    act.Named = Pick(2) == 0 ? Tally : "";
                    act.Number = act.Named.empty() ? Pick(MCEventLimit::Animation + 2) - 1 : 0;
                    break;
                }
                case MCEventAct::Sound:
                    act.Number = Pick(MCEventLimit::Sound + 1);
                    break;
                case MCEventAct::Support:
                {
                    act.Support = Pick(MCEventWords::Supports.size());
                    act.Number = 1 + Pick(MCEventLimit::Strikes);
                    break;
                }
                case MCEventAct::Contact:
                {
                    act.Things = Things();
                    act.IsFirst = Pick(2) == 0;
                    act.OnSensors = act.IsFirst && Pick(2) == 0;
                    break;
                }
                case MCEventAct::CloseBay:
                    act.Things = {House()};
                    break;
                case MCEventAct::End:
                    act.Ending = static_cast<MCEventEnding>(Pick(MCEventWords::Ends.size()));
                    break;
                case MCEventAct::Salvage:
                {
                    act.Things = {House()};
                    act.Parts = {{.Name = "Laser", .Count = 1 + Pick(MCEventLimit::Salvage)}};
                    break;
                }
                case MCEventAct::Orders:
                {
                    act.Units = {"sleeper", "reserve"};
                    act.Orders = {{.Do = MCUnitOrder::GoTo, .Run = Pick(2) == 0, .Path = {Cell(), Cell()}}};

                    if (Pick(2) == 0)
                    {
                        act.Orders.push_back({.Do = MCUnitOrder::Sentry, .Until = {.Seconds = 1 + Pick(90)}});
                        act.Orders.push_back({.Do = MCUnitOrder::StartOver});
                    }

                    break;
                }
            }

            return act;
        }

        std::mt19937& _random;
        bool _match = false;
        size_t _trains = 0;
        bool _isFirst = false;
    };

    /// <summary>A mission of anything its text can hold, from <paramref name="random"/>.</summary>
    MCMissionSource AnyMission(std::mt19937& random)
    {
        const auto pick = [&random](size_t most) { return static_cast<int32_t>(random() % most); };
        const auto cell = [&pick]
        { return MCMapCell{.Col = pick(MCMissionLimit::Cells), .Row = pick(MCMissionLimit::Cells)}; };
        const auto text = [&pick](std::string_view of)
        { return pick(3) == 0 ? "" : std::format("{} {} \"q\" \\ // \n", of, pick(99)); };
        MCMissionSource mission;
        mission.Kind = static_cast<MCMissionKind>(pick(2));
        const bool match = mission.Kind == MCMissionKind::Match;
        mission.Title = std::format("Map {}", pick(100));
        mission.TimeOfDay = pick(MCMissionWords::TimesOfDay.size());
        mission.Weather = pick(MCMissionWords::Weathers.size());
        mission.TimeLimit = pick(3) == 0 ? 0 : 180 + pick(1000);
        const size_t teams = match ? 2 : 1;

        if (match)
        {
            mission.Description = text("Take it");
            mission.ThirdSide = pick(2) == 0 ? "Renegades" : "Garrison";
            mission.ThirdSideFights = pick(MCMissionWords::ThirdSideFights.size());

            for (const MCMapOptionKey& option : MCMapOptionKeys)
            {
                if (pick(3) == 0)
                {
                    mission.MatchOptions.push_back(
                        {.Key = std::string(option.Key),
                         .Value = std::string(option.Values[static_cast<size_t>(pick(option.Values.size()))])});
                }
            }
        }
        else
        {
            mission.Teams[0].Briefing = {.Objectives = text("Go"),
                                         .Description = text("Fire"),
                                         .TacticalWarnings = "",
                                         .TacticalNotices = text("Out")};
            mission.TechnologyBase = pick(MCMissionWords::TechnologyBases.size());
            mission.Teams[0].CameraDrones = pick(6);
            constexpr std::array<int32_t, 2> ForceCounts = {1, MCForceLimit::Copies};
            constexpr std::array<int32_t, 3> ShopCounts = {MCShopCount::NoLimit, MCShopCount::None, 7};
            constexpr std::array<int32_t, 2> PilotCounts = {MCShopCount::None, 1};

            for (int32_t i = pick(3); i > 0; i--)
            {
                mission.Force.Units.push_back(
                    {.Type = "Vulture J", .Number = 1 + pick(9), .Equipment = AnyEquipment(random)});
            }

            mission.Force.Pilots = pick(2) == 0 ? std::vector<std::string>() : std::vector<std::string>{"Hawk", "Isis"};
            mission.Force.Parts = AnyCounts(random, ForceCounts);
            mission.Shop.Start = pick(2) == 0 ? std::nullopt : std::optional(pick(MCShopStarts.size()));
            mission.Shop.Units = AnyCounts(random, ShopCounts);
            mission.Shop.Parts = AnyCounts(random, ShopCounts);
            mission.Shop.Pilots = AnyCounts(random, PilotCounts);
        }

        const size_t buildings = static_cast<size_t>(pick(5));
        const size_t units = static_cast<size_t>(pick(6));

        for (size_t i = 0; i < buildings; i++)
        {
            MCMissionBuilding building{.Name = std::format("house {}", i), .Type = "House", .At = cell()};
            building.Side = pick(2) == 0 ? std::nullopt : std::optional(pick(match ? 4 : 3));

            if (i > 0 && pick(2) == 0)
            {
                building.Controls = {"house 0"};
            }

            if (pick(4) == 0)
            {
                building.Label = std::format("House {}", i);
                building.Animation = pick(MCMissionLimit::Animations + 1);
            }

            building.IsLeftAlone = !match && pick(4) == 0;

            mission.Buildings.push_back(building);
        }

        for (size_t i = 0; i < units; i++)
        {
            MCMissionUnitSource unit{
                .Name = std::format("unit {}", i), .Type = "Vulture J", .At = cell(), .Side = 1 + pick(match ? 3 : 2)};
            unit.Facing = pick(MCMissionWords::Facings.size());
            unit.Pilot = pick(2) == 0 ? std::nullopt : std::optional(pick(MCMissionWords::Pilots.size()));
            unit.Color = pick(2) == 0 ? std::nullopt : std::optional(pick(MCMissionWords::Colors.size()));
            unit.Entry = pick(3) == 0 ? MCUnitEntry::OutOfPlay : pick(500);
            unit.Equipment = AnyEquipment(random);
            const auto someOrders = [&](bool last)
            {
                MCMissionOrders orders;
                // The kinds from the first to none, or to the last of all, in turn.
                orders.Do =
                    static_cast<MCUnitOrder>(pick(static_cast<size_t>(MCUnitOrder::StartOver) + (last ? 1 : 0)));

                // Only what those orders have; a second house or unit to be about.
                switch (orders.Do)
                {
                    case MCUnitOrder::GoTo:
                    case MCUnitOrder::PatrolLoop:
                    case MCUnitOrder::PatrolLinear:
                    {
                        orders.Path.assign(static_cast<size_t>(pick(MCMissionLimit::Path)) + 1, cell());
                        orders.Delay = pick(60);
                        orders.MoveAndFire = pick(2) == 0;
                        break;
                    }
                    case MCUnitOrder::DestroyStructure:
                    {
                        if (pick(2) == 0)
                        {
                            orders.Wall = cell();
                        }
                        break;
                    }
                    case MCUnitOrder::Guard:
                        orders.Target = buildings > 0 ? "house 0" : "";
                        break;
                    case MCUnitOrder::DestroyUnit:
                    case MCUnitOrder::Escort:
                    {
                        orders.Target = i > 0 ? "unit 0" : "";
                        orders.Direction = orders.Do == MCUnitOrder::Escort ? pick(MCEscortDirection::Most + 1) : 0;
                        break;
                    }
                    default:
                        break;
                }

                if (orders.Do < MCUnitOrder::None)
                {
                    orders.Engage = pick(2) == 0 ? pick(700) : MCEngageRadii[static_cast<size_t>(pick(4))];
                    orders.Tactic = pick(MCMissionWords::Tactics.size());
                    orders.Chase = pick(3) == 0 ? MCMissionLimit::ChaseLeast + pick(900) : 0;
                    orders.LeastValue = pick(3) == 0 ? 1 + pick(900) : 0;
                    orders.Run = pick(2) == 0;
                }

                if (orders.Do == MCUnitOrder::PatrolLoop || orders.Do == MCUnitOrder::PatrolLinear)
                {
                    orders.Rounds = pick(3);
                }

                if (orders.Do != MCUnitOrder::StartOver && (pick(3) == 0 || (!last && !orders.Ends())))
                {
                    orders.Until = {.Seconds = 1 + pick(90),
                                    .Hit = pick(2) == 0,
                                    .EnemyWithin = pick(700),
                                    .DamagedTo = pick(100),
                                    .Destroyed = i > 0 ? "unit 0" : "",
                                    .Captured = buildings > 0 && pick(2) == 0 ? "house 0" : ""};
                }

                return orders;
            };

            const size_t orders = static_cast<size_t>(pick(5));

            for (size_t each = 0; each < orders; each++)
            {
                unit.Then.push_back(someOrders(each + 1 == orders));
            }

            unit.Orders = someOrders(false);
            unit.UnitFile = !unit.Equipment.has_value() && pick(4) == 0 ? "PM207350" : "";
            unit.PilotFile = pick(4) == 0 ? "PMW00339" : "";

            if (!match)
            {
                unit.Group = pick(3) == 0 ? 1 + pick(MCMissionLimit::Groups) : 0;
                unit.PlaceInGroup = unit.Group > 0 ? 1 + pick(MCMissionLimit::UnitsInGroup) : 0;
                unit.Shift = {
                    .X = pick(3) == 0 ? 21 - pick(43) : 0, .Y = pick(3) == 0 ? -pick(300) : 0, .Rotation = -pick(2)};
            }

            if (!match && i < MCUnitsForPlayer && pick(4) == 0)
            {
                unit.JoinsPlayer = true;
                unit.Side = MCMapSide::Team1;
                unit.Entry = MCUnitEntry::Asleep;
            }

            mission.Units.push_back(unit);
        }

        if (!match)
        {
            mission.MusicTrack = pick(MCMissionLimit::MusicTracks + 1);

            for (int32_t i = pick(3); i > 0; i--)
            {
                mission.TrainCars.push_back(
                    {.File = std::string(
                         MCTrainCarFiles[static_cast<size_t>(pick(static_cast<int32_t>(MCTrainCarFiles.size())))]),
                     .Train = static_cast<int32_t>(mission.TrainCars.size()) + 1,
                     .X = pick(MCMissionLimit::FromMiddle),
                     .Y = -pick(MCMissionLimit::FromMiddle),
                     .Rotation = MCTrainWays[static_cast<size_t>(pick(static_cast<int32_t>(MCTrainWays.size())))]});
            }
        }

        mission.Markers.assign(static_cast<size_t>(pick(3)), cell());

        for (size_t team = 0; team < teams; team++)
        {
            mission.Teams[team].ResourcePoints = pick(3) * 50'000;
            mission.Teams[team].DropWeight = 5 + pick(900);
            mission.Teams[team].LargeArtillery = pick(6);
            mission.Teams[team].Briefing.TacticalNotices = text("Out");

            if (team == 1)
            {
                mission.Teams[team].Briefing.Title = pick(2) == 0 ? std::nullopt : std::optional(text("Ours"));
            }

            // Units that join the player are the third lance.
            const bool hasJoining = std::ranges::any_of(mission.Units, &MCMissionUnitSource::JoinsPlayer);
            const int32_t zones = pick(4);
            mission.DropZones[team].assign(
                static_cast<size_t>(hasJoining ? (std::min)(zones, 2) : zones),
                {.At = cell(), .Formation = {.Facing = pick(8), .Square = pick(2) == 0 ? 0 : pick(8)}});

            for (int32_t i = pick(5); i > 0; i--)
            {
                MCMissionObjective objective{
                    .Do = static_cast<MCObjectiveKind>(pick(static_cast<int32_t>(MCMissionWords::Objectives.size()))),
                    .Description = "Do it"};
                const bool ofUnits = objective.Do == MCObjectiveKind::DestroyUnits ||
                                     objective.Do == MCObjectiveKind::GuardUnits ||
                                     objective.Do == MCObjectiveKind::CaptureUnits;

                if (objective.Do == MCObjectiveKind::MoveToArea)
                {
                    objective.At = cell();
                    objective.Radius = 1 + pick(300);
                    objective.Who = pick(match ? MCObjectiveMover::AllAllies : MCObjectiveMover::AllAllies + 1);
                    objective.ClearOfEnemies = objective.Who != MCObjectiveMover::OneUnit && pick(2) == 0;
                }
                else if (objective.Do == MCObjectiveKind::DestroyEnemies ||
                         objective.Do == MCObjectiveKind::KeepEnemies || objective.Do == MCObjectiveKind::GuardForce)
                {
                    // A solo mission's are counted against its units.
                    if (!match)
                    {
                        continue;
                    }

                    const bool guards = objective.Do == MCObjectiveKind::GuardForce;
                    objective.Number = 1 + pick(3);
                    objective.Force = guards && pick(2) == 0 ? MCObjectiveForce::Enemies : MCObjectiveForce::Own;
                    objective.WithdrawnCount = objective.Do != MCObjectiveKind::KeepEnemies && pick(2) == 0;
                }
                else if (objective.Do != MCObjectiveKind::DestroyAll && objective.Do != MCObjectiveKind::ByEvents)
                {
                    if ((ofUnits ? units : buildings) == 0)
                    {
                        continue;
                    }

                    objective.Targets = {ofUnits ? "unit 0" : "house 0"};
                    objective.Number = pick(2);
                }

                objective.IsByScript = objective.Do == MCObjectiveKind::ByEvents && pick(2) == 0;
                objective.TimeLimit = mission.TimeLimit > 0 ? 0 : pick(3) * 60;
                objective.Reward = match ? 0 : pick(3) * 1000;
                objective.Primary = pick(2) == 0;
                objective.Marker = pick(2) == 0;
                objective.AfterPrevious = !mission.Objectives[team].empty() && pick(2) == 0;
                mission.Objectives[team].push_back(objective);
            }
        }

        // Events are about things the mission has.
        if (buildings > 0 && units > 0 && mission.TimeLimit > 0 && !mission.Objectives[0].empty() && pick(2) == 0)
        {
            constexpr std::array<std::pair<std::string_view, int32_t>, 2> Later = {
                {{"sleeper", MCUnitEntry::Asleep}, {"reserve", MCUnitEntry::OutOfPlay}}};

            for (const auto& [name, entry] : Later)
            {
                mission.Units.push_back({.Name = std::string(name), .Type = "Vulture J", .At = cell(), .Side = 1});
                mission.Units.back().Entry = entry;
            }

            mission.Events = AnyEvents(random, match, mission.TrainCars.size()).Some();
        }

        return mission;
    }
}

TEST_CASE("an escort's side is the degrees the game turns from the way its unit faces")
{
    for (int32_t side = 0; side < static_cast<int32_t>(MCMissionWords::Directions.size()); side++)
    {
        CHECK_EQ(MCEscortDirection::Of(MCEscortDirection::Sides[static_cast<size_t>(side)]), side);
    }

    // What 1998's editor wrote, whichever of its eight was chosen.
    for (int32_t place = 0; place < static_cast<int32_t>(MCMissionWords::Directions.size()); place++)
    {
        CHECK_EQ(MCMissionWords::Directions[static_cast<size_t>(MCEscortDirection::Of(place))], "ahead");
    }

    CHECK_EQ(MCEscortDirection::InTurn(-MCEscortDirection::Sides[1]), MCEscortDirection::Sides.back());
}

TEST_CASE("a mission written by hand reads as what it says")
{
    const MCMissionReading reading = MCReadMission(Hold);
    CHECK_EQ(MistakesWith("Hold the pad", "Hold the pad"), "");
    const MCMissionSource& mission = reading.Mission;
    CHECK(mission.Kind == MCMissionKind::Match);
    CHECK_EQ(mission.TimeOfDay, 2);
    CHECK_EQ(mission.Weather, 3);
    CHECK_EQ(mission.Teams[0].ResourcePoints, 180000);
    CHECK_EQ(mission.Teams[1].ResourcePoints, 100000);
    CHECK_EQ(mission.ThirdSideFights, 2);
    CHECK((mission.MatchOptions == std::vector<MCMapOptionValue>{{"Sensors", "off"}, {"Pilot", "veteran"}}));
    CHECK((mission.DropZones[1][2] == MCMissionDropZone{.At = {.Col = 352, .Row = 52}}));
    CHECK((mission.FindBuilding("pad gates")->get().Controls == std::vector<std::string>{"south gate"}));
    CHECK_EQ(mission.FindBuilding("tower")->get().Side.value(), MCMapSide::Third);
    CHECK(!mission.FindBuilding("south gate")->get().Side.has_value());
    CHECK_EQ(mission.TimeLimit, 1200);
    const auto guard = mission.FindUnit("guard 1");
    REQUIRE(guard.has_value());
    CHECK_EQ(guard->get().Facing, 2);
    CHECK_EQ(*guard->get().Pilot, 4);
    CHECK(guard->get().Orders.Do == MCUnitOrder::PatrolLoop);
    CHECK_EQ(guard->get().Orders.Engage, 650);
    CHECK(guard->get().Orders.Run);
    const auto breacher = mission.FindUnit("breacher");
    REQUIRE(breacher.has_value());
    CHECK_EQ(breacher->get().Entry, 180);
    CHECK((breacher->get().Orders.Wall == MCMapCell{.Col = 102, .Row = 69}));
    CHECK(!breacher->get().Pilot.has_value());
    CHECK_EQ(breacher->get().RepairsAt, 40);
    CHECK_EQ(mission.FindUnit("shadow")->get().RepairsAt, 0);
    CHECK(guard->get().FocusFire);
    CHECK(!breacher->get().FocusFire);
    CHECK_EQ(mission.FindUnit("shadow")->get().Orders.Direction, MCEscortDirection::Sides[5]);
    REQUIRE_EQ(mission.Objectives[0].size(), size_t{2});
    CHECK(mission.Objectives[0][0].Marker);
    CHECK(!mission.Objectives[0][1].Primary);
    CHECK((reading.PlaceOf("units/shadow/orders/target") == MCTextPlace{.Line = 31, .Column = 99}));
    // What isn't in the text is where what it's in is.
    CHECK_EQ(reading.PlaceOf("units/shadow/pilot").Line, 31);
}

TEST_CASE("each mistake in a mission's text is named with its line")
{
    CHECK_EQ(MistakesWith("\"night\"", "\"nigt\""), "7: \"time of day\" can't be \"nigt\"; did you mean \"night\"?");
    CHECK_EQ(MistakesWith("\"night\"", "\"noon time\""), "7: \"time of day\" must be \"day\", \"dusk\" or \"night\"");
    CHECK_EQ(MistakesWith("\"facing\": \"northwest\"", "\"fcing\": \"northwest\""),
             "26: units, guard 1: \"fcing\" isn't known here; did you mean \"facing\"?");
    CHECK_EQ(MistakesWith("\"facing\": \"northwest\"", "\"facing\": 90"),
             "26: units, guard 1: \"facing\" must be \"southeast\", \"northeast\", \"northwest\" or \"southwest\"");
    CHECK_EQ(MistakesWith("\"type\": \"Mad Cat A\", ", ""), "25: units, guard 1: \"type\" is missing");
    CHECK_EQ(MistakesWith("[\"south gate\"]", "[\"suoth gate\"]"),
             "21: no building is named \"suoth gate\"; did you mean \"south gate\"?");
    CHECK_EQ(MistakesWith("\"target\": \"breacher\"", "\"target\": \"tower\""), "31: no unit is named \"tower\"");
    CHECK_EQ(MistakesWith("\"targets\": [\"tower\"], ", ""), "35: \"capture buildings\" needs \"targets\"");
    CHECK_EQ(MistakesWith("\"tower\": {", "\"tower\": { \"label\": \"The Tower\", \"animation\": 8,"), "");
    CHECK_EQ(MistakesWith("\"tower\": {", "\"tower\": { \"label\": \"The \\\"Tower\\\"\","),
             "20: the label of \"tower\" can't have a \" or a line break, or the words [Campaign] or FITend");

    // The game ends a match's copy of the mission's file at these, wherever they are on a line.
    for (const std::string_view label : {"Depot [Campaign]", "FITend"})
    {
        CHECK_EQ(MistakesWith("\"tower\": {", std::format("\"tower\": {{ \"label\": \"{}\",", label)),
                 "20: the label of \"tower\" can't have a \" or a line break, or the words [Campaign] or FITend");
    }

    CHECK_EQ(MistakesWith("\"tower\": {", "\"tower\": { \"animation\": 9,"),
             "20: buildings, tower: \"animation\" must be a whole number from 0 to 8");
    CHECK_EQ(MistakesWith("\"wall\": [102, 69]", "\"wall\": [102, 720]"),
             "30: units, breacher, orders: a place in \"wall\" must be [column, row], each from 0 to 719");
    CHECK_EQ(MistakesWith("\"3:00\"", "\"late\""),
             "29: units, breacher: \"comes in at\" must be minutes and seconds, as "
             "\"3:00\", up to \"99:59\", or \"asleep\" or \"never\"");
    CHECK_EQ(MistakesWith("\"repairs at\": 40", "\"repairs at\": 100"),
             "29: units, breacher: \"repairs at\" must be a whole number from 1 to 99");
    CHECK_EQ(MistakesWith("\"focus fire\": true", "\"focus fire\": 6"),
             "26: units, guard 1: \"focus fire\" must be true or false");
    CHECK_EQ(MistakesWith("\"engage\": \"long\"", "\"engage\": \"long\", \"chase\": 100"),
             "27: units, guard 1, orders: \"chase\" must be a whole number from 275 to 10000");
    CHECK_EQ(MistakesWith("\"engage\": \"long\"", "\"engage\": \"long\", \"least value\": 0"),
             "27: units, guard 1, orders: \"least value\" must be a whole number from 1 to 10000");
    CHECK_EQ(MistakesWith("\"time limit\": 20", "\"time limit\": \"20 min\""),
             "9: \"time limit\" must be 0 for none, or 3 to 999 minutes");
    CHECK_EQ(MistakesWith("\"time limit\": 20", "\"time limit\": 2"),
             "9: \"time limit\" must be 0 for none, or 3 to 999 minutes");
    // Minutes and seconds go as far as minutes do.
    CHECK_EQ(MistakesWith("\"time limit\": 20", "\"time limit\": \"120:30\""), "");
    CHECK_EQ(MistakesWith("\"time limit\": 20", "\"time limit\": \"999:00\""), "");
    CHECK_EQ(MistakesWith("\"time limit\": 20", "\"time limit\": \"999:01\""),
             "9: \"time limit\" must be 0 for none, or 3 to 999 minutes");
    CHECK_EQ(MistakesWith("\"3:00\"", "\"100:00\""),
             "29: units, breacher: \"comes in at\" must be minutes and seconds, as "
             "\"3:00\", up to \"99:59\", or \"asleep\" or \"never\"");
    CHECK_EQ(MistakesWith("[31, 341], \"side\": \"team 2\"", "[31, 341], \"side\": \"neutral\""),
             "31: shadow: a unit has a side, not \"neutral\"");
    CHECK_EQ(MistakesWith("\"title\": \"Pad\"", "\"title\": \"Pad \u732b 2\""),
             "5: \"title\" has a letter the game can't show: \"\u732b\"");
    CHECK_EQ(MistakesWith("\"title\": \"Pad\"", "\"title\": \"D\u00e9p\u00f4t \u2122\""), "");
    // A name's length is its letters', not its bytes'.
    const auto quotedAccents = [](size_t letters)
    {
        std::string name = "\"";

        for (size_t letter = 0; letter < letters; letter++)
        {
            name += "\u00e9";
        }

        return name + "\"";
    };

    const auto named = [&quotedAccents](size_t letters) { return MistakesWith("\"guard 1\"", quotedAccents(letters)); };

    CHECK_EQ(named(MCMissionLimit::Name), "");
    CHECK_EQ(named(MCMissionLimit::Name + 1), "25: a name in \"units\" has 1 to 40 characters");
    CHECK_EQ(MistakesWith("\"small artillery\": 2", "\"briefing\": { \"title\": \"Ours\" }"),
             "11: team 1's title is the mission's own \"title\"");
    CHECK_EQ(MistakesWith("\"name\": \"Garrison\"", "\"name\": \" Garrison\""),
             "13: third side: \"name\" can't be empty, or have a \" in it or a space at an end");
    // As long as the game keeps it, in its letters.
    CHECK_EQ(MistakesWith("\"Garrison\"", quotedAccents(MCThirdSideNameMost)), "");
    CHECK_EQ(MistakesWith("\"sensors\": \"off\"", "\"sensor\": \"off\""),
             "14: \"sensor\" isn't known here; did you mean \"sensors\"?");
    CHECK_EQ(MistakesWith("\"format\": 1", "\"format\": 2"),
             "3: this mission is from a later Redux HD: update to open it");
    CHECK_EQ(MistakesWith("\"tower\": {", "\"shadow\": {"),
             "20: a building and a unit are both named \"shadow\"\n35: no building is named \"tower\"");
    CHECK_EQ(MistakesWith("\"path\": [[203, 300], [210, 296]], ", ""), "27: guard 1: \"patrol loop\" needs a \"path\"");
    CHECK_EQ(MistakesWith("\"title\": \"Pad\",", "\"title\": \"Pad\""), "5: a comma or a } is missing before '\"'");

    // Every one of them, from the top down, in one reading.
    std::string text(Hold);
    text.replace(text.find("\"night\""), 7, "\"nigt\"");
    text.replace(text.find("\"elite\""), 7, "\"best\"");
    text.replace(text.find("\"radius\": 120"), 13, "\"radius\": 0");
    CHECK_EQ(MCReadMission(text).Mistakes.size(), size_t{3});
}

/// <summary>What an objective says that can't be so, or not in that kind of mission.</summary>
TEST_CASE("each mistake in an objective is named with its line")
{
    constexpr std::string_view Area = "\"radius\": 120, \"primary\": false";
    constexpr std::string_view All = "\"do\": \"destroy all enemies\"";
    CHECK_EQ(MistakesWith("\"targets\": [\"tower\"]", "\"targets\": [\"tower\"], \"number\": 2"),
             "35: \"capture buildings\": \"number\" is 2, and it has 1 \"targets\"");
    CHECK_EQ(MistakesWith(Area, "\"clear of enemies\": true"),
             "36: \"clear of enemies\" needs \"who\" \"all units\" or \"all allies\"");
    CHECK_EQ(MistakesWith(Area, "\"who\": \"all allies\""),
             "36: a match has no allies: a unit's side is one of its teams");
    CHECK_EQ(MistakesWith(Area, "\"lost once primaries are won\": true"),
             "36: \"lost once primaries are won\" is for an objective that isn't primary, with one that is");
    CHECK_EQ(MistakesWith(All, "\"do\": \"destroy enemies\""),
             "38: \"destroy enemies\" needs \"number\" or \"type\"; for every one there is \"destroy all enemies\"");
    CHECK_EQ(MistakesWith(All, "\"do\": \"destroy enemies\", \"type\": \"Mad Cat\""),
             "38: a match's players choose their units, so \"type\" is a solo mission's; name the map's own in "
             "\"targets\"");
    CHECK_EQ(MistakesWith(All, "\"do\": \"guard force\", \"force\": \"allies\""),
             "38: a match has no allies: a unit's side is one of its teams");
    CHECK_EQ(MistakesWith(All, "\"do\": \"destroy all enemies\", \"reward\": 500"),
             "38: \"reward\" is a solo mission's: a match's players aren't paid");
    CHECK_EQ(MistakesWith(All, "\"do\": \"destroy units\", \"targets\": [\"shadow\"], \"withdrawn count\": true"),
             "38: objectives, team 2, 1: \"withdrawn count\" isn't known here; it may have \"do\", \"description\", "
             "\"targets\", \"number\", \"time limit\", \"reward\", \"primary\", \"lost once primaries are won\", "
             "\"marker\" or \"complete previous\"");

    // The game's list holds both teams'.
    std::string seven;

    for (int32_t i = 0; i < 7; i++)
    {
        seven += "{ \"do\": \"let no enemy leave\" }, ";
    }

    CHECK_EQ(
        MistakesWith("[{ \"do\": \"destroy all enemies\"", std::format("[{}{{ \"do\": \"destroy all enemies\"", seven)),
        "33: a match holds 8 objectives: team 1 has 2 and team 2 has 8");
}

/// <summary>
/// EB-173: 1998's "Enemies Allowed in Area", ticked, asked for an area without any. A text that says it means that still,
/// and stays as it is until the objective changes; the words for it now say so.
/// </summary>
TEST_CASE("an area's \"enemies allowed\" is one clear of enemies")
{
    std::string text(Hold);
    constexpr std::string_view Radius = "\"radius\": 120";
    text.replace(text.find(Radius), Radius.size(), "\"radius\": 120, \"enemies allowed\": true");
    MCMissionSource mission = MCReadMission(text).Mission;
    MCMissionObjective& area = mission.Objectives[0][1];
    CHECK_EQ(area.Who, MCObjectiveMover::AllUnits);
    CHECK(area.ClearOfEnemies);
    CHECK_EQ(MCMissionText(mission, text), text);

    area.Radius = 90;
    CHECK(MCMissionText(mission, text).contains("\"enemies allowed\": true"));
    area.ClearOfEnemies = false;
    const std::string changed = MCMissionText(mission, text);
    CHECK(!changed.contains("enemies allowed"));
    CHECK(changed.contains("\"who\": \"all units\""));
    CHECK(!changed.contains("clear of enemies"));
}

TEST_CASE("a solo mission's force, shop and a unit's equipment read as they say, and each mistake is named")
{
    const MCMissionReading reading = MCReadMission(Raid);
    CHECK_EQ(MistakesWith("Raid", "Raid", Raid), "");
    const MCMissionForce& force = reading.Mission.Force;
    REQUIRE_EQ(force.Units.size(), size_t{2});
    CHECK((force.Units[0] == MCStartingUnit{.Type = "Mad Cat W", .Number = 2, .Equipment = std::nullopt}));
    CHECK_EQ(force.Units[1].Number, 1);
    CHECK((force.Units[1].Equipment == std::vector<MCNamedCount>{{"Laser", 2}, {"C ER PPC", 1}}));
    CHECK((force.Pilots == std::vector<std::string>{"Hawk", "Siren"}));
    CHECK((force.Parts == std::vector<MCNamedCount>{{"Laser", 4}, {"LR Missile/15", 1}}));
    const MCMissionShop& shop = reading.Mission.Shop;
    CHECK(shop.Start == static_cast<int32_t>(MCShopStart::InnerSphere));
    CHECK((shop.Units == std::vector<MCNamedCount>{
                             {"Mad Cat W", 2}, {"Atlas A", MCShopCount::None}, {"Harasser", MCShopCount::NoLimit}}));
    CHECK((shop.Pilots == std::vector<MCNamedCount>{{"Isis", MCShopCount::None}, {"Beast", 1}}));
    const auto bare = reading.Mission.FindUnit("bare");
    REQUIRE(bare.has_value());
    // No weapons at all, which isn't its variant's.
    CHECK((bare->get().Equipment == std::vector<MCNamedCount>()));
    CHECK_EQ(reading.PlaceOf("force/parts/LR Missile/15").Line, 12);
    CHECK_EQ(reading.PlaceOf("force/units/2/equipment/C ER PPC").Line, 9);
    CHECK_EQ(MCMissionText(reading.Mission, Raid), std::string(Raid));

    CHECK_EQ(MistakesWith("\"number\": 2", "\"number\": 0", Raid),
             "8: force, units, 1: \"number\" must be a whole number from 1 to 50");
    CHECK_EQ(MistakesWith("\"number\": 2", "\"number\": 50", Raid),
             "7: force: it has 51 units, and a player may own 50");
    CHECK_EQ(MistakesWith("\"Laser\": 2, ", "\"Laser\": 33, ", Raid),
             "9: force, units, 2: \"Laser\" must be a whole number from 0 to 32");
    CHECK_EQ(MistakesWith("\"Laser\": 4, ", "\"Laser\": \"no limit\", ", Raid),
             "12: force: \"Laser\" must be a whole number from 1 to 1000");
    CHECK_EQ(MistakesWith("\"Laser\": 4, ", "\"Laser\": 4, \"laser\": 1, ", Raid),
             "12: force: \"laser\" is given twice");
    CHECK_EQ(MistakesWith("\"Atlas A\": \"none\"", "\"Atlas A\": 0", Raid),
             "16: shop: \"Atlas A\" must be \"none\" or \"no limit\", or a whole number from 1 to 1000");
    CHECK_EQ(MistakesWith("\"Beast\": \"for sale\"", "\"Beast\": 2", Raid),
             "18: shop: \"Beast\" must be \"for sale\" or \"none\"");
    CHECK_EQ(MistakesWith("\"starts with\": \"inner sphere\"", "\"starts with\": \"is\"", Raid),
             "15: shop: \"starts with\" must be \"inner sphere\", \"clan\" or \"nothing\"");
    CHECK_EQ(MistakesWith("\"parts\": { \"Laser\": 10 }", "\"parts\": [\"Laser\"]", Raid),
             "17: shop: \"parts\" must be { \"name\": number }");
    // A match has neither.
    CHECK_EQ(MistakesWith("\"title\": \"Pad\",", "\"title\": \"Pad\", \"force\": {},").substr(0, 27),
             "5: \"force\" isn't known here");
}

TEST_CASE("a mission's events read as they say, and each mistake in one is named")
{
    constexpr std::string_view Events = R"("events": {
    "taken": {
      "when": [{ "captured": "tower", "by": "team 1" }, { "time": "1:30" }],
      "only if": { "any of": [{ "chance": 50 }, { "destroyed": [[102, 69], "south gate"] }] },
      "do": [
        { "say": "Taken.", "to": "team 1" }, { "wait": "0:10" },
        { "bring in": "late" }, { "objective": 1, "of": "team 1", "is": "done" }
      ]
    },
    "last": { "when": { "after": "taken", "seconds": 5 }, "do": { "earthquake": [100, 100] } },
    "sent": {
      "when": { "time": "2:00" },
      "do": { "orders": [{ "do": "go to", "path": [[90, 90]] }, { "do": "guard", "target": "tower" }], "for": "late" }
    }
  },
  "units": {
    "late": { "type": "Bulldog", "at": [31, 341], "side": "team 2", "comes in at": "never" },)";
    std::string text(Hold);
    constexpr std::string_view Units = "\"units\": {";
    text.replace(text.find(Units), Units.size(), Events);
    const MCMissionReading reading = MCReadMission(text);
    REQUIRE_EQ(reading.Mission.Events.size(), 3);
    const MCMissionEvent& taken = reading.Mission.Events[0];
    CHECK_EQ(taken.Name, "taken");
    REQUIRE_EQ(taken.When.size(), 2);
    CHECK_EQ(taken.When[0].Things.front().Name, "tower");
    CHECK_EQ(taken.When[0].Force.value_or(-1), MCEventForce::First);
    CHECK_EQ(taken.When[1].Seconds, 90);
    REQUIRE_EQ(taken.OnlyIf.size(), 1);
    REQUIRE_EQ(taken.OnlyIf[0].Among.size(), 2);
    CHECK_EQ(taken.OnlyIf[0].Among[0].Number, 50);
    CHECK(taken.OnlyIf[0].Among[1].Things.front().Cell == std::optional(MCMapCell{.Col = 102, .Row = 69}));
    REQUIRE_EQ(taken.Do.size(), 4);
    CHECK_EQ(taken.Do[0].Line, "Taken.");
    CHECK_EQ(taken.Do[1].Seconds, 10);
    CHECK_EQ(taken.Do[2].Units.front(), "late");
    const MCEventAction& sent = reading.Mission.Events[2].Do.front();
    CHECK_EQ(sent.Units.front(), "late");
    REQUIRE_EQ(sent.Orders.size(), 2);
    CHECK_EQ(sent.Orders[0].Path.front().Col, 90);
    CHECK_EQ(sent.Orders[1].Target, "tower");
    const std::vector<std::string> about = {"tower", "south gate"};
    CHECK_EQ(MCBuildingsOfEvents(reading.Mission.Events), about);

    // An earthquake reaches further than units are looked for near a place, and is at its hardest.
    const MCEventAction& quake = reading.Mission.Events[1].Do.front();
    CHECK_EQ(quake.Within, MCEventLimit::QuakeWithinStart);
    CHECK_EQ(quake.Number, MCEventLimit::Strength);
    CHECK_EQ(reading.Mistakes.size(), 0);
    CHECK_EQ(MistakesWith("{ \"earthquake\": [100, 100] }", "{ \"strike\": \"tower\", \"with\": \"small artillery\" }",
                          text),
             "");
    CHECK_EQ(MistakesWith("\"earthquake\": [100, 100]", "\"earthquake\": [100, 100], \"strength\": 101", text),
             "33: events, last, do: \"strength\" must be a whole number from 1 to 100");

    // A place can be anywhere in its cell, and a match shows one to a team.
    CHECK_EQ(MistakesWith("\"earthquake\": [100, 100]", "\"reveal\": [100, 100, 12, -5], \"to\": \"team 2\"", text),
             "");
    CHECK_EQ(MistakesWith("\"earthquake\": [100, 100]", "\"reveal\": [100, 100], \"to\": \"enemy\"", text),
             "33: events, last, do: \"to\" must be \"team 1\" or \"team 2\"");
    CHECK_EQ(MistakesWith("\"earthquake\": [100, 100]", "\"earthquake\": [100, 100, 12, -31]", text),
             "33: events, last, do: a place in \"earthquake\" must be [column, row, shift x, shift y]: the first two "
             "from 0 to 719, the others from -30 to 30");

    CHECK_EQ(MistakesWith("\"say\": \"Taken.\"", "\"say\": \"Tower #2 is ours.\"", text),
             "29: taken: \"say\" can't have #, // or /* in it");
    CHECK_EQ(MistakesWith("\"captured\": \"tower\"", "\"captured\": \"towre\"", text),
             "26: taken: no building is named \"towre\"; did you mean \"tower\"?");
    CHECK_EQ(MistakesWith("\"captured\": \"tower\"", "\"captured\": [102, 69]", text),
             "26: taken: \"captured\" needs a building's name");
    CHECK_EQ(MistakesWith("{ \"time\": \"1:30\" }", "{ \"chance\": 50 }", text),
             "26: taken: \"chance\" goes in \"only if\"");
    CHECK_EQ(MistakesWith("\"after\": \"taken\"", "\"after\": \"last\"", text),
             "33: last: an event can't come after itself");
    CHECK_EQ(MistakesWith("\"objective\": 1", "\"objective\": 3", text), "30: taken: team 1 has no objective 3");
    CHECK_EQ(MistakesWith("\"bring in\": \"late\"", "\"wake\": \"late\"", text),
             "30: taken: \"wake\" needs its unit to say \"comes in at\": \"asleep\"");
    CHECK_EQ(MistakesWith("\"target\": \"tower\" }]", "\"target\": \"towre\" }]", text),
             "36: sent: no building is named \"towre\"; did you mean \"tower\"?");
    CHECK_EQ(MistakesWith("\"path\": [[90, 90]]", "\"until\": { \"destroyed\": \"late\" }", text),
             "36: sent: a unit's orders can't wait for its own end\n36: sent: \"go to\" needs a \"path\"");
    CHECK_EQ(MistakesWith("\"path\": [[90, 90]]", "\"path\": [[90, 90]], \"until\": { \"captured\": \"late\" }", text),
             "36: sent: a unit's orders can't wait for its own end");
    CHECK_EQ(MistakesWith("\"path\": [[90, 90]]", "\"path\": [[90, 90]], \"until\": { \"captured\": \"towre\" }", text),
             "36: sent: no building or unit is named \"towre\"; did you mean \"tower\"?");
    CHECK_EQ(MistakesWith("\"for\": \"late\"", "\"for\": \"later\"", text),
             "36: sent: no unit is named \"later\"; did you mean \"late\"?");
    CHECK_EQ(MistakesWith("\"do\": \"go to\", \"path\": [[90, 90]]", "\"do\": \"attack\"", text),
             "36: sent: \"attack\" never ends, so the orders after it are never done; give it an \"until\"");
    // A unit is given an event's orders to do something about one thing: it says which.
    CHECK_EQ(MistakesWith(", \"target\": \"tower\" }]", " }]", text), "36: sent: \"guard\" needs a \"target\"");
    CHECK_EQ(MistakesWith("\"guard\", \"target\": \"tower\" }]", "\"escort\" }]", text),
             "36: sent: \"escort\" needs a \"target\"");
    CHECK_EQ(MistakesWith("\"guard\", \"target\": \"tower\" }]", "\"destroy unit\" }]", text),
             "36: sent: \"destroy unit\" needs a \"target\"");
    CHECK_EQ(MistakesWith("\"guard\", \"target\": \"tower\" }]", "\"destroy structure\" }]", text),
             "36: sent: \"destroy structure\" needs a \"target\" or a \"wall\"");
    CHECK_EQ(MistakesWith("\"guard\", \"target\": \"tower\" }]", "\"destroy structure\", \"wall\": [102, 69] }]", text),
             "");
    CHECK_EQ(MistakesWith("\"wait\": \"0:10\"", "\"wiat\": \"0:10\"", text),
             "29: events, taken, do, 2: \"wiat\" isn't known here; did you mean \"wait\"?");
}

/// <summary>
/// A drop zone is its place alone, as it always was, or with the way its units face and the way their square goes; and a
/// text that says a start value keeps it.
/// </summary>
TEST_CASE("a mission's drop zone has a facing and a square of its own")
{
    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "solo",
  "drop zones": [
    [45, 180],
    { "at": [60, 180], "facing": "northeast", "square": "north" },
    { "at": [75, 180], "square": "south" } // As it was.
  ]
}
)";
    const MCMissionReading reading = MCReadMission(Text);
    REQUIRE(reading.Mistakes.empty());
    const std::vector<MCMissionDropZone> zones = {
        {.At = {.Col = 45, .Row = 180}},
        {.At = {.Col = 60, .Row = 180}, .Formation = {.Facing = 3, .Square = 4}},
        {.At = {.Col = 75, .Row = 180}}};
    CHECK(reading.Mission.DropZones[0] == zones);
    CHECK_EQ(MCMissionText(reading.Mission, Text), Text);
    const std::string written = MCMissionText(reading.Mission);
    CHECK(written.contains("{ \"at\": [60, 180], \"facing\": \"northeast\", \"square\": \"north\" }"));
    CHECK(!written.contains("{ \"at\": [45, 180]") && !written.contains("{ \"at\": [75, 180]"));
    CHECK(MCReadMission(written).Mission.DropZones[0] == zones);
    MCMissionSource turned = reading.Mission;
    turned.DropZones[0][0].Formation.Facing = 6;
    CHECK(MCReadMission(MCMissionText(turned, Text)).Mission == turned);
    CHECK_EQ(MistakesWith("[45, 180]", "{ \"at\": [45, 180], \"facing\": \"nort\" }", Text),
             "5: drop zones, 0: \"facing\" can't be \"nort\"; did you mean \"north\"?");
    CHECK_EQ(MistakesWith("[45, 180]", "{ \"at\": [45, 180], \"square\": 90 }", Text),
             "5: drop zones, 0: \"square\" must be \"south\", \"southeast\", \"east\", \"northeast\", \"north\", "
             "\"northwest\", \"west\" or \"southwest\"");
    CHECK_EQ(MistakesWith("[45, 180]", "{ \"facing\": \"north\" }", Text), "5: drop zones, 0: \"at\" is missing");
    // Of a solo mission alone: how many units it takes, and where they are.
    const std::string special = MCMissionText(
        [&reading]
        {
            MCMissionSource mission = reading.Mission;
            mission.DropZones[0][0].Formation = {
                .Units = 2, .First = {.X = 17, .Y = -3}, .Rest = MCDropZone::Square{{{0, -200}, {0, -400}, {0, -600}}}};
            return mission;
        }(),
        Text);
    CHECK(special.contains(R"("units": 2, "shift x": 17, "shift y": -3, "others": [[0, -200], [0, -400], [0, -600]])"));
    const MCMissionReading specialRead = MCReadMission(special);
    CHECK(specialRead.Mistakes.empty());
    const MCDropZoneFormation& formation = specialRead.Mission.DropZones[0][0].Formation;
    CHECK_EQ(formation.Units, 2);
    CHECK((formation.First == MCDropZone::Offset{.X = 17, .Y = -3}));
    CHECK((formation.Places() == MCDropZone::Square{{{0, -200}, {0, -400}, {0, -600}}}));
    CHECK_EQ(MistakesWith("[45, 180]", "{ \"at\": [45, 180], \"units\": 5 }", Text),
             "5: drop zones, 0: \"units\" must be a whole number from 1 to 4");
    CHECK_EQ(MistakesWith("[45, 180]", "{ \"at\": [45, 180], \"others\": [[0, -200], [0, -400]] }", Text),
             "5: drop zones, 0: \"others\" must be 3 places [x, y] in [ ], each number from -5000 to 5000");
    // The degrees of a mission's file are the ways', any turns off.
    CHECK_EQ(MCDropZone::WayOf(-135).value_or(-1), 5);
    CHECK_EQ(MCDropZone::WayOf(180 + 360).value_or(-1), 4);
    CHECK(!MCDropZone::WayOf(100).has_value());

    for (int32_t way = 0; way < static_cast<int32_t>(MCMissionWords::Ways.size()); way++)
    {
        CHECK_EQ(MCDropZone::WayOf(MCDropZone::DegreesOf(way)).value_or(-1), way);
    }
}

TEST_CASE("a unit named as a force stays that unit in a mission's text")
{
    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "solo",
  "units": {
    "Enemy": { "type": "Bulldog", "at": [31, 341], "side": "enemy" },
    "scout": { "type": "Bulldog", "at": [41, 341], "side": "enemy" }
  },
  "events": {
    "near": { "when": { "near": [100, 100], "who": ["Enemy"] }, "do": { "alarm": "on" } },
    "left": { "when": { "units left": ["Enemy"], "at most": 0 }, "do": { "alarm": "off" } },
    "scouted": { "when": { "near": [100, 100], "who": ["scout"] }, "do": { "alarm": "on" } },
    "force": { "when": { "near": [100, 100], "who": "enemy" }, "do": { "alarm": "on" } }
  }
}
)";
    const MCMissionReading reading = MCReadMission(Text);
    REQUIRE_EQ(reading.Mission.Events.size(), 4);
    const std::string written = MCMissionText(reading.Mission);
    CHECK(MCReadMission(written).Mission.Events == reading.Mission.Events);
    // One no force is named as is written without its list, as before.
    CHECK(written.contains("\"who\": \"scout\""));
}

TEST_CASE("a mission's events that can't happen are told of, and an objective no event decides")
{
    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "match",
  "time limit": 10,
  "events": {
    "in time": { "when": { "time": "10:00" }, "do": { "alarm": "on" } },
    "too late": { "when": { "time": "10:01" }, "do": { "alarm": "on" } },
    "next": { "when": { "after": "too late" }, "do": { "alarm": "off" } },
    "a": { "when": { "after": "b" }, "do": { "alarm": "on" } },
    "b": { "when": { "after": "a" }, "do": { "alarm": "on" } },
    "either": { "when": { "any of": [{ "after": "a" }, { "time left": "1:00" }] }, "do": { "alarm": "on" } },
    "not then": {
      "when": { "after": "either" }, "only if": { "not": { "time": "20:00" } },
      "do": { "objective": 2, "of": "team 1", "is": "done" }
    }
  },
  "objectives": {
    "team 1": [{ "do": "decided by events" }, { "do": "decided by events" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    const auto warnings = [](const std::string& text)
    {
        const MCMissionReading reading = MCReadMission(text);
        CHECK_EQ(reading.Mistakes.size(), 0);
        std::string lines;

        for (const std::string& warning : MCEventWarnings(reading.Mission))
        {
            lines += warning + "\n";
        }

        return lines;
    };

    CHECK_EQ(warnings(std::string(Text)), "\"too late\" can't happen: the mission ends at 10:00\n"
                                          "\"next\" can't happen: it waits for \"too late\", which can't\n"
                                          "\"a\" can't happen: it waits for \"b\", which can't\n"
                                          "\"b\" can't happen: it waits for \"a\", which can't\n"
                                          "No event decides objective 1 of team 1\n");

    // One that a script of the map's own decides waits for no event.
    std::string scripted(Text);
    constexpr std::string_view First = "[{ \"do\": \"decided by events\" }";
    scripted.replace(scripted.find(First), First.size(), "[{ \"do\": \"decided by events\", \"own script\": true }");
    CHECK(!warnings(scripted).contains("No event decides"));

    // Without a time limit any time comes.
    std::string endless(Text);
    constexpr std::string_view Left = "\"time left\": \"1:00\"";
    endless.replace(endless.find(Left), Left.size(), "\"after\": \"b\"");
    constexpr std::string_view Limit = "  \"time limit\": 10,\n";
    endless.erase(endless.find(Limit), Limit.size());
    CHECK_EQ(warnings(endless), "\"a\" can't happen: it waits for \"b\", which can't\n"
                                "\"b\" can't happen: it waits for \"a\", which can't\n"
                                "\"either\" can't happen: it waits for \"b\", which can't\n"
                                "\"not then\" can't happen: it waits for \"either\", which can't\n"
                                "No event decides objective 1 of team 1\n"
                                "No event decides objective 2 of team 1\n");

    // A unit that nothing brings in is near no place, unless enough of the others are.
    constexpr std::string_view Waits = R"({
  "format": 1,
  "kind": "match",
  "units": {
    "guard": { "type": "Bulldog", "at": [31, 341], "side": "team 2" },
    "relief": { "type": "Bulldog", "at": [41, 341], "side": "team 2", "comes in at": "never" }
  },
  "events": {
    "held": {
      "when": { "near": [100, 100], "who": ["guard", "relief"], "at least": "all" },
      "do": { "objective": 1, "of": "team 1", "is": "done" }
    }
  },
  "objectives": {
    "team 1": [{ "do": "decided by events" }],
    "team 2": [{ "do": "destroy all enemies" }]
  }
}
)";
    CHECK_EQ(warnings(std::string(Waits)),
             "\"held\" can't happen: no event brings in \"relief\" (only a script of your own could)\n"
             "No event decides objective 1 of team 1\n");
    const auto with = [&Waits](std::string_view from, std::string_view to)
    {
        std::string changed(Waits);
        return changed.replace(changed.find(from), from.size(), to);
    };

    CHECK_EQ(warnings(with("\"at least\": \"all\"", "\"at least\": 1")), "");
    // Of a force, the units named before it was picked (the Events box keeps them) don't matter.
    MCMissionSource ofForce = MCReadMission(Waits).Mission;
    ofForce.Events[0].When[0].Force = MCEventForce::Second;
    CHECK_EQ(MCEventWarnings(ofForce).size(), 0);
    CHECK_EQ(
        warnings(with(
            "\"events\": {",
            "\"events\": { \"help\": { \"when\": { \"time\": \"1:00\" }, \"do\": { \"bring in\": \"relief\" } },")),
        "");
}

TEST_CASE("a mission's text written again changes only what changed")
{
    MCMissionSource mission = MCReadMission(Hold).Mission;
    CHECK_EQ(MCMissionText(mission, Hold), std::string(Hold));
    mission.Units[0].At.Row = 301;
    mission.Units[1].Orders.Delay = 0;
    mission.Teams[1].DropWeight = 700;
    std::string wanted(Hold);
    wanted.replace(wanted.find("[203, 300], \"side\""), 10, "[203, 301]");
    wanted.erase(wanted.find(", \"delay\": 10"), 13);
    wanted.insert(wanted.find("\n  },\n  \"third side\""), ",\n    \"team 2\": { \"drop weight\": 700 }");
    CHECK_EQ(MCMissionText(mission, Hold), wanted);

    // The map has its units and buildings by their places, whatever the text's order.
    mission = MCReadMission(Hold).Mission;
    std::swap(mission.Units[0], mission.Units[1]);
    std::swap(mission.Buildings[0], mission.Buildings[2]);
    CHECK_EQ(MCMissionText(mission, Hold), std::string(Hold));
}

TEST_CASE("a mission's events moved are written in their new order, which is the order they happen in")
{
    std::string text(Hold);
    constexpr std::string_view Units = "  \"units\": {";
    text.insert(text.find(Units), R"(  "events": {
    // The horn.
    "loud": { "when": { "time": "1:00" }, "do": { "say": "Alarm.", "to": "team 1" } },
    "quiet": { "when": { "time": "1:00" }, "do": { "say": "All clear.", "to": "team 1" } }
  },
)");
    MCMissionSource mission = MCReadMission(text).Mission;
    REQUIRE_EQ(mission.Events.size(), 2);
    std::swap(mission.Events[0], mission.Events[1]);
    const std::string moved = MCMissionText(mission, text);
    CHECK(MCReadMission(moved).Mission.Events == mission.Events);
    CHECK(moved.contains(R"(  "events": {
    "quiet": { "when": { "time": "1:00" }, "do": { "say": "All clear.", "to": "team 1" } },
    // The horn.
    "loud": { "when": { "time": "1:00" }, "do": { "say": "Alarm.", "to": "team 1" } }
  },
)"));
}

TEST_CASE(
    "a thing changed to any other kind takes along nothing its text spelled out that the new kind reads otherwise")
{
    /// <summary>A place in the text below, and what may stand there of each kind.</summary>
    struct MCKinds
    {
        std::string_view Place;
        std::vector<std::string_view> Each;
    };

    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "match",
  "time limit": 20,
  "buildings": {
    "tower": { "type": "Air Control Tower", "at": [207, 305] },
    "south gate": { "type": "Gate", "at": [201, 318] }
  },
  "events": {
    "first": { "when": { "time": "1:00" }, "do": { "alarm": "on" } },
    "second": { "when": { @when }, "do": { @do } }
  },
  "units": {
    "guard": { "type": "Bulldog", "at": [203, 300], "side": "team 1", "orders": { @orders } },
    "other": { "type": "Bulldog", "at": [31, 341], "side": "team 2" },
    "sleeper": { "type": "Bulldog", "at": [40, 341], "side": "team 2", "comes in at": "asleep" },
    "late": { "type": "Bulldog", "at": [50, 341], "side": "team 2", "comes in at": "never" }
  },
  "objectives": { "team 1": [{ @objective }] }
}
)";
    const std::array<MCKinds, 4> places = {{
        {"@orders",
         {R"("do": "attack")", R"("do": "sentry")", R"("do": "guard", "target": "tower")",
          R"("do": "go to", "path": [[90, 90]])", R"("do": "patrol loop", "path": [[90, 90]])",
          R"("do": "patrol linear", "path": [[90, 90]])", R"("do": "destroy structure", "target": "tower")",
          R"("do": "destroy unit", "target": "other")", R"("do": "ambush")", R"("do": "escort", "target": "other")",
          R"("do": "none")", R"("do": "withdraw")"}},
        {"@when",
         {R"("time": "2:00")", R"("time left": "2:00")", R"("captured": "tower")", R"("destroyed": "tower")",
          R"("damaged": "tower", "to": 50)", R"("near": "tower", "who": "team 2")", R"("units left": "team 1")",
          R"("after": "first")", R"("objective": 1, "of": "team 1", "is": "done")", R"("any of": [{ "time": "2:00" }])",
          R"("not": { "captured": "tower" })", R"("fighting": "other")"}},
        {"@do",
         {R"("wait": "0:10")", R"("wake": "sleeper")", R"("bring in": "late")", R"("say": "Now.")",
          R"("voice": "objective complete")", R"("alarm": "on")", R"("destroy": "tower")",
          R"("damage": "tower", "to": 50)", R"("side": "tower", "is": "team 1")",
          R"("capture": "tower", "is": "allowed")", R"("objective": 1, "of": "team 1", "is": "done")",
          R"("reveal": "tower")", R"("gate": "south gate", "is": "open")",
          R"("marker": 1, "of": "team 1", "at": [90, 90])", R"("strike": "tower")", R"("earthquake": "tower")",
          R"("orders": { "do": "sentry" }, "for": "other")"}},
        {"@objective",
         {R"("do": "destroy all enemies")", R"("do": "destroy units", "targets": ["other"])",
          R"("do": "destroy buildings", "targets": ["tower"])", R"("do": "guard units", "targets": ["guard"])",
          R"("do": "move to area", "at": [90, 90])", R"("do": "destroy enemies", "number": 2)",
          R"("do": "let no enemy leave")", R"("do": "guard force", "number": 1)", R"("do": "decided by events")"}},
    }};
    // What the text may leave out, as it may be spelled out: some of it wrong for a kind, or another value than its own.
    constexpr std::array<std::string_view, 24> Defaults = {R"("rounds": 0)",
                                                           R"("engage": "short")",
                                                           R"("tactic": "default")",
                                                           R"("speed": "walk")",
                                                           R"("move and fire": false)",
                                                           R"("delay": 0)",
                                                           R"("direction": "ahead")",
                                                           R"("wall": [102, 69])",
                                                           R"("at least": 1)",
                                                           R"("within": 100)",
                                                           R"("within": 500)",
                                                           R"("strength": 100)",
                                                           R"("to": "team 1")",
                                                           R"("seconds": 5)",
                                                           R"("with": "large artillery")",
                                                           R"("radius": 75)",
                                                           R"("enemies allowed": false)",
                                                           R"("who": "all units")",
                                                           R"("clear of enemies": false)",
                                                           R"("force": "own")",
                                                           R"("reward": 0)",
                                                           R"("primary": true)",
                                                           R"("marker": false)",
                                                           R"("withdrawn count": false)"};

    // The text with <what> at <place>, and each other place's first kind.
    const auto textWith = [&](std::string_view place, std::string_view what)
    {
        std::string text(Text);

        for (const MCKinds& kinds : places)
        {
            text.replace(text.find(kinds.Place), kinds.Place.size(), kinds.Place == place ? what : kinds.Each.front());
        }

        return text;
    };

    int32_t spelled = 0;

    for (const MCKinds& kinds : places)
    {
        for (const std::string_view from : kinds.Each)
        {
            std::string what(from);

            for (const std::string_view unsaid : Defaults)
            {
                const std::string more = std::format("{}, {}", what, unsaid);

                if (MCReadMission(textWith(kinds.Place, more)).Mistakes.empty())
                {
                    what = more;
                    spelled++;
                }
            }

            const std::string old = textWith(kinds.Place, what);

            for (const std::string_view to : kinds.Each)
            {
                const MCMissionReading wanted = MCReadMission(textWith(kinds.Place, to));
                REQUIRE_EQ(wanted.Mistakes.empty() ? "" : wanted.Mistakes.front().What, "");
                const std::string written = MCMissionText(wanted.Mission, old);
                const MCMissionReading reading = MCReadMission(written);

                if (!reading.Mistakes.empty() || !(reading.Mission == wanted.Mission))
                {
                    FAIL(std::format("{} to {}: {}\n{}", what, to,
                                     reading.Mistakes.empty() ? "another mission" : reading.Mistakes.front().What,
                                     written));
                }
            }
        }
    }

    CHECK(spelled > 0);
    // What the thing's kind still has stays spelled out, with its comments.
    std::string text =
        textWith("@orders", R"("do": "go to", /* the pad */ "path": [[90, 90]], "delay": 0 /* at once */)");
    MCMissionSource mission = MCReadMission(text).Mission;
    mission.Units[0].Orders.Path[0].Row = 91;
    const std::string moved = MCMissionText(mission, text);
    text.replace(text.find("[[90, 90]]"), 10, "[[90, 91]]");
    CHECK_EQ(moved, text);
}

TEST_CASE("what a thing of another kind drops, no other thing does")
{
    const std::string text = R"({
  "format": 1,
  "kind": "match",
  "title": "Pad",
  // By day, for the shadows.
  "time of day": "day",
  "units": {
    // The guard.
    "guard": { "type": "Bulldog", "at": [203, 300], "side": "team 1", /* the pad */ "orders": { "do": "go to", "path": [[90, 90]], "delay": 0 } }
  },
  "objectives": { "team 1": [{ "do": "destroy all enemies", "reward": 0 /* none in a match */ }] }
}
)";
    const MCMissionReading reading = MCReadMission(text);
    REQUIRE_EQ(reading.Mistakes.empty() ? "" : reading.Mistakes.front().What, "");
    MCMissionSource mission = reading.Mission;
    mission.Title = "The Pad";
    mission.Units[0].At.Col = 204;
    mission.Units[0].Orders = {.Do = MCUnitOrder::Sentry};
    mission.Objectives[0][0].Description = "Win";
    std::string wanted = text;
    const auto put = [&wanted](std::string_view was, std::string_view now)
    { wanted.replace(wanted.find(was), was.size(), now); };
    put("Pad", "The Pad");
    put("203", "204");
    put(R"("do": "go to", "path": [[90, 90]], "delay": 0)", R"("do": "sentry")");
    put(R"(enemies", )", R"(enemies", "description": "Win", )");
    CHECK_EQ(MCMissionText(mission, text), wanted);
}

TEST_CASE("a text that can't be changed to say its mission is written anew")
{
    // What only a match has, spelled out though it's empty, in the text of what is now a solo mission.
    const std::string text = "{\n  \"format\": 1,\n  \"kind\": \"match\",\n  \"match options\": {}\n}\n";
    REQUIRE(MCReadMission(text).Mistakes.empty());
    const MCMissionSource mission{.Kind = MCMissionKind::Solo};
    CHECK_EQ(MCMissionText(mission, text), MCMissionText(mission));
}

TEST_CASE("a match option written in capitals changes and goes as any other")
{
    std::string text(Hold);
    constexpr std::string_view Sensors = "\"sensors\"";
    text.replace(text.find(Sensors), Sensors.size(), "\"Sensors\"");
    MCMissionSource mission = MCReadMission(text).Mission;
    CHECK_EQ(MCMissionText(mission, text), text);
    mission.MatchOptions[0].Value = "on";
    CHECK(MCReadMission(MCMissionText(mission, text)).Mission == mission);
    mission.MatchOptions.erase(mission.MatchOptions.begin());
    CHECK(MCReadMission(MCMissionText(mission, text)).Mission == mission);
    CHECK_EQ(MistakesWith(R"({ "sensors": "off", "most skilled pilot": "veteran" })", "false"),
             "14: \"match options\" must be { \"name\": \"value\" }");
}

/// <summary>What a mission of the game's campaigns has that no box of the map editor sets.</summary>
TEST_CASE("a single-player mission's train, music and special units are read, and their mistakes told")
{
    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "solo",
  "music track": 5,
  "units": {
    "ace": {
      "type": "Mad Cat A", "at": [31, 341], "side": "enemy", "unit file": "PM207350", "pilot file": "PMW00339",
      "group": 12, "place in group": 5, "shift x": -21, "shift rotation": 30
    },
    "raven": {
      "type": "Raven J", "at": [41, 341], "side": "allied", "comes in at": "asleep", "joins the player": true
    }
  },
  "train cars": [{ "file": "engine", "x": -640, "y": 1280, "rotation": 45 }]
}
)";
    const auto mistakesWith = [Text](std::string_view from, std::string_view to)
    {
        std::string changed(Text);
        changed.replace(changed.find(from), from.size(), to);
        std::string said;

        for (const MCTextMistake& mistake : MCReadMission(changed).Mistakes)
        {
            said += mistake.What + "\n";
        }

        return said;
    };

    const MCMissionReading reading = MCReadMission(Text);
    CHECK_EQ(mistakesWith("solo", "solo"), "");
    REQUIRE_EQ(reading.Mission.Units.size(), 2);
    CHECK_EQ(reading.Mission.MusicTrack, 5);
    CHECK_EQ(reading.Mission.Units[0].UnitFile, "PM207350");
    CHECK_EQ(reading.Mission.Units[0].Group, 12);
    CHECK((reading.Mission.Units[0].Shift == MCUnitShift{.X = -21, .Rotation = 30}));
    CHECK(reading.Mission.Units[1].JoinsPlayer);
    REQUIRE_EQ(reading.Mission.TrainCars.size(), 1);
    CHECK_EQ(reading.Mission.TrainCars[0].X, -640);
    CHECK_EQ(reading.Mission.TrainCars[0].Train, 1);

    // Only a unit of the player's own side that waits asleep can join, and one's equipment is its file's.
    CHECK(mistakesWith("\"side\": \"allied\"", "\"side\": \"enemy\"").contains("joins the player"));
    CHECK(mistakesWith("\"asleep\"", "\"1:00\"").contains("joins the player"));
    CHECK(mistakesWith("\"group\": 12,", "\"group\": 12, \"equipment\": { \"C ER PPC\": 1 },").contains("unit file"));
    // The game reads eight letters of a unit's file, and more of a pilot's.
    CHECK_EQ(mistakesWith("PM207350", "customta"), "");
    CHECK(mistakesWith("PM207350", "customtank").contains("\"unit file\""));
    CHECK_EQ(mistakesWith("PMW00339", "customtank"), "");
    CHECK(!mistakesWith("\"music track\": 5", "\"music track\": 6").empty());
    CHECK(!mistakesWith("\"place in group\": 5", "\"place in group\": 13").empty());
    CHECK(!mistakesWith("\"shift x\": -21", "\"shift x\": -401").empty());
    CHECK(!mistakesWith("\"x\": -640", "\"x\": -640000").empty());

    // The game stops as it starts a mission with a train that isn't along its track, or has no car, or another's.
    CHECK_EQ(mistakesWith("\"rotation\": 45", "\"rotation\": 90"),
             "the first car of train 1 points along its track: use 45, -45, 135 or -135\n");
    CHECK_EQ(mistakesWith("\"x\": -640", "\"train\": 2, \"x\": -640"),
             "number the trains 1, 2, 3 and so on: each one needs a car\n");
    CHECK(mistakesWith("\"engine\"", "\"PV20600\"").contains("the game has no train car \"PV20600\""));
    CHECK_EQ(mistakesWith("\"engine\"", "\"TrainOne\""), "");

    // Those that join are the player's third lance.
    CHECK_EQ(mistakesWith("\"music track\": 5", "\"music track\": 5, \"drop zones\": [[9, 9], [40, 9]]"), "");
    CHECK_EQ(mistakesWith("\"music track\": 5", "\"music track\": 5, \"drop zones\": [[9, 9], [40, 9], [70, 9]]"),
             "units that join the player are the third lance: use at most 2 drop zones\n");
}

/// <summary>A train's speed is a solo mission's to set, of a train that it has: one that has no engine stays where it is.</summary>
TEST_CASE("a mission's event sets the speed of a train")
{
    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "solo",
  "train cars": [
    { "file": "engine", "x": -640, "y": 1280, "rotation": 45 },
    { "file": "trainone", "train": 2, "x": 640, "y": 1280, "rotation": 45 }
  ],
  "events": {
    "leaves": { "when": { "time": "0:10" }, "do": [{ "train speed": 8 }, { "train speed": 0, "train": 2 }] }
  }
}
)";
    const auto readWith = [Text](std::string_view from, std::string_view to)
    {
        std::string changed(Text);
        changed.replace(changed.find(from), from.size(), to);
        return MCReadMission(changed);
    };

    const auto mistakeWith = [&readWith](std::string_view from, std::string_view to)
    {
        const std::vector<MCTextMistake> mistakes = readWith(from, to).Mistakes;
        return mistakes.empty() ? std::string() : mistakes.front().What;
    };

    const MCMissionReading reading = MCReadMission(Text);
    REQUIRE(reading.Mistakes.empty());
    REQUIRE_EQ(reading.Mission.Events.size(), 1U);
    CHECK((reading.Mission.Events[0].Do ==
           std::vector<MCEventAction>{{.Act = MCEventAct::TrainSpeed, .Number = 8, .Train = 1},
                                      {.Act = MCEventAct::TrainSpeed, .Number = 0, .Train = 2}}));
    CHECK_EQ(MCMissionText(reading.Mission, Text), Text);
    CHECK(MCEventWarnings(reading.Mission).empty());

    CHECK(mistakeWith("\"train speed\": 0, \"train\": 2", "\"train speed\": 0, \"train\": 3")
              .ends_with("there's no train 3"));
    CHECK(mistakeWith("\"train speed\": 8", "\"train speed\": 46").contains("\"train speed\""));
    CHECK(mistakeWith("\"train speed\": 8", "\"train speed\": -1").contains("\"train speed\""));
    CHECK(mistakeWith("\"train speed\": 0, \"train\": 2", "\"train speed\": 0, \"train\": 5").contains("\"train\""));
    CHECK((MCEventWarnings(readWith("\"train speed\": 0", "\"train speed\": 5").Mission) ==
           std::vector<std::string>{"\"leaves\" can't move train 2, which has no engine"}));

    const std::string twice =
        mistakeWith("\"when\": { \"time\": \"0:10\" }", "\"when\": { \"destroyed\": [1, 1], \"train\": 1 }");
    CHECK(twice.ends_with("car 1 is there twice"));

    // A match has no trains.
    constexpr std::string_view Title = "\"title\": \"Pad\",";
    constexpr std::string_view Leaves =
        R"("events": { "leaves": { "when": { "time": "0:10" }, "do": { "train speed": 8 } } },)";
    CHECK(MistakesWith(Title, std::string(Title).append(Leaves))
              .contains("\"train speed\" is for a solo mission: a match has no trains"));
}

/// <summary>A switch or a counter has its own name in the script, but not where the script means something else by it, or
/// has a building called so.</summary>
TEST_CASE("what events keep has a name in the script that nothing else has")
{
    const auto keeps = [](MCEventAct kind, std::string_view name)
    { return MCMissionEvent{.Do = {{.Act = kind, .Named = std::string(name)}}}; };
    const std::vector<MCMissionEvent> events = {
        keeps(MCEventAct::Switch, "GateIsOpen"), keeps(MCEventAct::Switch, "MissionOrders"),
        keeps(MCEventAct::Switch, "missionBrain_7"), keeps(MCEventAct::Counter, "Two words"),
        keeps(MCEventAct::Counter, "Barn")};
    const MCKeptNames names(events, {"Barn", "Counter1Has"});
    CHECK_EQ(names.Of(MCEventAct::Switch, "GateIsOpen"), "GateIsOpen");
    CHECK_EQ(names.Of(MCEventAct::Switch, "MissionOrders"), "Switch2Is");
    CHECK_EQ(names.Of(MCEventAct::Switch, "missionBrain_7"), "Switch3Is");
    CHECK_EQ(names.Of(MCEventAct::Counter, "Two words"), "Counter2Has");
    CHECK_EQ(names.Of(MCEventAct::Counter, "Barn"), "Counter3Has");
}

/// <summary>What the events of a solo mission's alone say that can't be, and what a match has none of.</summary>
TEST_CASE("a solo mission's events with switches, lost units and salvage say what is the matter")
{
    constexpr std::string_view Text = R"({
  "format": 1,
  "kind": "solo",
  "units": {
    "scout": { "type": "Bulldog", "at": [40, 40], "side": "enemy" }
  },
  "events": {
    "falls": {
      "when": [
        { "switch": "ready", "is": "on" },
        { "units lost": "enemy", "how": "withdrawn", "at least": 1 }
      ],
      "do": { "end mission": "won" }
    },
    "starts": { "when": { "time": "0:01" }, "always": true, "do": { "switch": "ready", "is": "on" } }
  }
}
)";
    const auto mistakesWith = [Text](std::string_view from, std::string_view to)
    {
        std::string changed(Text);
        REQUIRE(changed.contains(from));
        changed.replace(changed.find(from), from.size(), to);
        std::string said;

        for (const MCTextMistake& mistake : MCReadMission(changed).Mistakes)
        {
            said += (said.empty() ? "" : "\n") + mistake.What;
        }

        return said;
    };

    CHECK_EQ(mistakesWith("\"won\"", "\"won\""), "");
    CHECK_EQ(mistakesWith(", \"at least\": 1", ""),
             "falls: a force that is captured or withdrawn needs a number: \"at least\"");
    CHECK_EQ(mistakesWith("\"withdrawn\"", "\"asleep\""),
             "events, falls, when, 2: \"how\" must be \"destroyed\", \"destroyed or withdrawn\", \"captured\" or "
             "\"withdrawn\"");
    CHECK_EQ(mistakesWith("\"do\": { \"switch\"", "\"again\": true, \"do\": { \"switch\""),
             "starts: an event has \"always\" or \"again\", not both");
    CHECK_EQ(mistakesWith("{ \"switch\": \"ready\", \"is\": \"on\" } }", "{ \"voice\": \"objective complete\" } }"),
             "starts: an event with \"always\" can't have \"voice\"");
    // A strike as often as the game looks, where something of the events' own holds it.
    CHECK_EQ(mistakesWith("{ \"switch\": \"ready\", \"is\": \"on\" } }", "{ \"strike\": [50, 50] } }"),
             "starts: an event with \"always\" needs a counter, a timer or a switch in \"when\" for its \"strike\"");
    CHECK_EQ(
        mistakesWith(
            "\"when\": { \"time\": \"0:01\" }, \"always\": true, \"do\": { \"switch\": \"ready\", \"is\": \"on\" }",
            "\"when\": { \"counter\": \"zone\", \"is\": \"exactly\", \"number\": 4 }, \"always\": true, "
            "\"do\": [{ \"strike\": [50, 50] }, { \"switch\": \"ready\", \"is\": \"on\" }, "
            "{ \"counter\": \"zone\", \"change\": \"add\", \"number\": 1 }]"),
        "");
    // How far a side is, the game says of its nearest unit alone.
    constexpr std::string_view Lost = "{ \"units lost\": \"enemy\", \"how\": \"withdrawn\", \"at least\": 1 }";
    CHECK_EQ(mistakesWith(Lost, "{ \"near\": [50, 50], \"who\": \"enemy\", \"any state\": true }"), "");
    CHECK_EQ(
        mistakesWith(Lost, "{ \"near\": [50, 50], \"who\": [\"scout\"], \"at least\": \"all\", \"any state\": true }"),
        "");
    CHECK_EQ(
        mistakesWith(Lost, "{ \"near\": [50, 50], \"who\": \"enemy\", \"at least\": \"all\", \"any state\": true }"),
        "falls: \"any state\" is for one unit of a side, or for units by name");
    CHECK_EQ(mistakesWith("{ \"end mission\": \"won\" }", "{ \"salvage\": \"scout\" }"),
             "falls: \"salvage\" needs its parts");
    CHECK_EQ(mistakesWith("{ \"end mission\": \"won\" }", "{ \"salvage\": \"scout\", \"parts\": { \"Laser\": 1 } }"),
             "");
    CHECK_EQ(mistakesWith("\"do\": { \"end mission\": \"won\" }",
                          "\"again\": true, \"do\": { \"salvage\": \"scout\", \"parts\": { \"Laser\": 1 } }"),
             "falls: an event with \"again\" can't have \"salvage\"");
    const auto withAct = [&mistakesWith](std::string_view act)
    { return mistakesWith("{ \"end mission\": \"won\" }", act); };
    CHECK_EQ(withAct("{ \"counter\": \"tally\", \"change\": \"by chance\", \"number\": 9999 }"), "");
    constexpr std::string_view NoSuchChance = "events, falls, do: \"number\" must be a whole number from 1 to 9999";
    CHECK_EQ(withAct("{ \"counter\": \"tally\", \"change\": \"by chance\", \"number\": 10000 }"), NoSuchChance);
    CHECK_EQ(withAct("{ \"counter\": \"tally\", \"change\": \"by chance\", \"number\": 0 }"), NoSuchChance);
    CHECK_EQ(withAct("{ \"counter\": \"tally\", \"change\": \"by chance\" }"), "");
    CHECK_EQ(withAct("{ \"strike\": [50, 50], \"seconds\": 3 }"), "");
    CHECK_EQ(withAct("{ \"strike\": [50, 50], \"seconds\": 2 }"),
             "events, falls, do: \"seconds\" must be a whole number from 3 to 60");
    // Only a unit asleep can wake: from the start, or by an event that brings it in so.
    CHECK_EQ(withAct("{ \"wake\": \"scout\" }"), "falls: \"wake\" needs its unit to say \"comes in at\": \"asleep\"");
    CHECK_EQ(mistakesWith("\"side\": \"enemy\" }", "\"side\": \"enemy\", \"comes in at\": \"never\" }"), "");
    std::string late(Text);
    late.replace(late.find("\"side\": \"enemy\" }"), std::string_view("\"side\": \"enemy\" }").size(),
                 "\"side\": \"enemy\", \"comes in at\": \"never\" }");
    late.replace(late.find("{ \"end mission\": \"won\" }"), std::string_view("{ \"end mission\": \"won\" }").size(),
                 "[{ \"bring in\": \"scout\", \"asleep\": true }, { \"wake\": \"scout\" }]");
    CHECK(MCReadMission(late).Mistakes.empty());
    // What happens all the while can't go by chance, nor bring in units to wake later.
    CHECK_EQ(mistakesWith("\"always\": true, ", "\"always\": true, \"only if\": { \"chance\": 50 }, "),
             "starts: an event with \"always\" can't have \"chance\"");
    CHECK_EQ(mistakesWith(
                 "\"do\": { \"switch\": \"ready\", \"is\": \"on\" }",
                 "\"do\": [{ \"switch\": \"ready\", \"is\": \"on\" }, { \"bring in\": \"scout\", \"asleep\": true }]"),
             "starts: an event with \"always\" can't have \"asleep\"\n"
             "starts: \"bring in\" needs its unit to say \"comes in at\": \"never\"");
    CHECK(mistakesWith("\"solo\"", "\"match\"")
              .contains("\"side\" must be \"neutral\", \"team 2\", \"team 1\" or \"third side\""));
}

/// <summary>What a solo mission's events say more than a match's of a gate, a side and an objective.</summary>
TEST_CASE("a match's events have no gate as it is, no hidden side and no silent objective")
{
    constexpr std::string_view Title = "\"title\": \"Pad\",";
    const auto mistakesOf = [Title](std::string_view act)
    {
        return MistakesWith(Title, std::string(Title)
                                       .append(R"("events": { "acts": { "when": { "time": "0:10" }, "do": )")
                                       .append(act)
                                       .append(" } },"));
    };

    CHECK_EQ(mistakesOf(R"({ "gate": [40, 40], "is": "as it is" })"), "5: acts: \"as it is\" is for a solo mission\n"
                                                                      "5: acts: \"gate\" needs a building's name");
    CHECK_EQ(mistakesOf(R"({ "side": [40, 40], "is": "team 1", "hidden": true })"),
             "5: acts: \"hidden\" is for a solo mission\n"
             "5: acts: \"side\" needs a building's name");
    CHECK_EQ(mistakesOf(R"({ "objective": 1, "of": "team 1", "is": "done", "silent": true })"),
             "5: events, acts, do: \"silent\" isn't known here; it may have \"objective\", \"of\" or \"is\"");
    CHECK_EQ(MistakesWith(Title, std::string(Title).append(
                                     R"("events": { "acts": { "when": { "units left": "team 1", "at most": 0,)"
                                     R"( "awake": true }, "do": { "alarm": "on" } } },)")),
             "5: acts: \"awake\" is for a solo mission");
    CHECK_EQ(MistakesWith(Title, std::string(Title).append(
                                     R"("events": { "acts": { "when": { "near": [50, 50], "who": "team 1",)"
                                     R"( "any state": true }, "do": { "alarm": "on" } } },)")),
             "5: acts: \"any state\" is for a solo mission");
}

TEST_CASE("any mission's text reads back as the mission, new or written over another's")
{
    std::mt19937 random(20261225);
    constexpr int32_t Rounds = 2000;
    std::string text;

    for (int32_t round = 0; round < Rounds; round++)
    {
        const MCMissionSource mission = AnyMission(random);

        for (const std::string& written : {MCMissionText(mission), MCMissionText(mission, text)})
        {
            const MCMissionReading reading = MCReadMission(written);

            if (!reading.Mistakes.empty() || !(reading.Mission == mission))
            {
                FAIL(std::format("round {}: {}\n{}", round,
                                 reading.Mistakes.empty() ? "another mission" : reading.Mistakes.front().What,
                                 written));
            }

            text = written;
        }
    }
}

TEST_CASE("a damaged mission's text is refused with its mistakes, whatever is in it")
{
    std::mt19937 random(20261225);
    constexpr std::string_view Bytes = "{}[]\",:/*\\0-9eE.\n\r\t \xC3\xFF";
    constexpr int32_t Rounds = 20000;
    int32_t refused = 0;

    for (int32_t round = 0; round < Rounds; round++)
    {
        std::string text(Hold);

        for (uint32_t change = random() % 4; change < 4; change++)
        {
            const size_t at = random() % text.size();

            switch (random() % 3)
            {
                case 0:
                    text[at] = Bytes[random() % Bytes.size()];
                    break;
                case 1:
                    text.erase(at, random() % 40);
                    break;
                default:
                    text.insert(at, text.substr(random() % text.size(), random() % 40));
                    break;
            }
        }

        const MCMissionReading reading = MCReadMission(text);
        refused += reading.Mistakes.empty() ? 0 : 1;

        // One that still reads is written again as itself.
        if (reading.Mistakes.empty() && MCMissionText(reading.Mission, text) != text)
        {
            FAIL(std::format("round {}: written again, it isn't the same text\n{}", round, text));
        }
    }

    CHECK(refused > Rounds / 2);
}

namespace
{
    /// <summary>The names read from <paramref name="block"/>, a line each, and whether that is all of them.</summary>
    std::string NamesIn(std::string_view block)
    {
        const MCBuildingLabelsRead read =
            MCBuildingLabels::In(std::format("FITini \r\n[Script]\r\nst Label0 = \"no\"\r\n{}", block));
        std::string names = read.IsWhole ? "" : "damaged: ";

        for (const MCBuildingLabel& label : read.Labels)
        {
            names += std::format("{} {}; ", label.PartId, label.Text);
        }

        return names;
    }
}

/// <summary>
/// The names of a mission's buildings are read as they are written, once through the block, by the game and the map editor
/// alike: to the first line that isn't the next one's, and no more than a map can have.
/// </summary>
TEST_CASE("a mission's names for its buildings are read to the first that is damaged")
{
    const std::vector<MCBuildingLabel> labels = {{.PartId = 44680, .Text = "West Pump"}, {.PartId = 5000, .Text = ""}};
    std::string block;

    for (const std::string& line : MCBuildingLabels::Lines(labels))
    {
        block += line + "\r\n";
    }

    CHECK_EQ(NamesIn(""), "");
    CHECK_EQ(NamesIn(block + "\r\n[Campaign]\r\nl Part2 = 1\r\n"), "44680 West Pump; 5000 ; ");
    CHECK_EQ(NamesIn(block + "FITend"), "44680 West Pump; 5000 ; ");
    CHECK_EQ(NamesIn("[BuildingLabels]\nl Part0=7\n\n  st Label0=\"A = B\"  "), "7 A = B; ");
    // As a match's own copy of the file would end there.
    CHECK_EQ(NamesIn(block + "l Part2 = 9\nst Label2 = \"A [Campaign]\"\n"), "damaged: 44680 West Pump; 5000 ; ");

    for (const std::string_view lines :
         {"l Part0 = 7\nl Part1 = 8\nst Label1 = \"B\"", "l Part1 = 8\nst Label1 = \"B\"", "st Label0 = \"B\"",
          "l Part0 = 4295011976\nst Label0 = \"B\"", "l Part0 = 7 8\nst Label0 = \"B\"", "l Part0 = 7\nst Label0 = B",
          "l Part0 = 7\nst Label0 = \"B\"C\"", "l Part0 = 7"})
    {
        CHECK_EQ(NamesIn(std::format("[BuildingLabels]\n{}\n[Campaign]", lines)), "damaged: ");
    }

    CHECK_EQ(NamesIn("[BuildingLabels]\nl Part0 = 7\nst Label0 = \"A\"\nl Part1 = 7\nst Label1 = \"B\"\n"),
             "damaged: 7 A; ");

    std::vector<MCBuildingLabel> many;

    for (size_t i = 0; i <= MCBuildingLabels::Most; i++)
    {
        many.push_back({.PartId = static_cast<int32_t>(i), .Text = "A"});
    }

    std::string text;

    for (const std::string& line : MCBuildingLabels::Lines(many))
    {
        text += line + "\n";
    }

    const MCBuildingLabelsRead read = MCBuildingLabels::In(text);
    CHECK_EQ(read.Labels.size(), MCBuildingLabels::Most);
    CHECK(!read.IsWhole);
}
