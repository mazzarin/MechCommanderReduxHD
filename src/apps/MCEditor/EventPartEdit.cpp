#include "stdafx.h"
#include "EventPartEdit.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EventFindings.h"
#include "MissionFile.h"
#include "ObjectLibrary.h"
#include "PieceCatalog.h"
#include "TileLibrary.h"

#include "mission/MCEventSentence.h"
#include "mission/MCMissionEventFields.h"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <span>
#include <utility>

using namespace MCMissionFields;

namespace
{
    /// <summary>A kind of condition or action, and what the box calls it.</summary>
    template <typename T> struct Kind
    {
        T kind;
        std::string_view name;
    };

    // Most used first: 1998's campaign by what its missions' scripts do (HISTORY.md, 25 Dec).
    constexpr std::array<Kind<MCEventAsk>, 12> ASKS = {{
        {MCEventAsk::Near, "Units are near a place"},
        {MCEventAsk::Damaged, "A building is damaged"},
        {MCEventAsk::Destroyed, "Buildings are destroyed"},
        {MCEventAsk::UnitsLeft, "Few units are left"},
        {MCEventAsk::Captured, "A building is captured"},
        {MCEventAsk::Time, "The mission has run for a time"},
        {MCEventAsk::TimeLeft, "Little time is left"},
        {MCEventAsk::After, "Another event has happened"},
        {MCEventAsk::Objective, "An objective is done or failed"},
        {MCEventAsk::Fighting, "Units are fighting"},
        {MCEventAsk::AnyOf, "Any of these"},
        {MCEventAsk::Chance, "By chance"},
    }};
    // Not an event's orders to units: the box shows them, and the mission's text changes them.
    constexpr std::array<Kind<MCEventAct>, 17> ACTS = {{
        {MCEventAct::Voice, "Play the computer's voice"},
        {MCEventAct::Wake, "Wake units"},
        {MCEventAct::Reveal, "Show a place on the map"},
        {MCEventAct::Marker, "Move an objective's marker"},
        {MCEventAct::Gate, "Open or close gates"},
        {MCEventAct::BringIn, "Bring in units"},
        {MCEventAct::Damage, "Damage buildings"},
        {MCEventAct::Destroy, "Destroy buildings"},
        {MCEventAct::Strike, "Call an artillery strike"},
        {MCEventAct::Say, "Show a message"},
        {MCEventAct::Wait, "Wait"},
        {MCEventAct::Objective, "Decide an objective"},
        {MCEventAct::Side, "Change a building's side"},
        {MCEventAct::Capture, "Allow or refuse a capture"},
        {MCEventAct::Alarm, "Sound or stop the alarm"},
        {MCEventAct::Earthquake, "Make an earthquake"},
        // The last, so the others keep their places where it isn't offered.
        {MCEventAct::TrainSpeed, "Set a train's speed"},
    }};

    // What a new condition or action starts with.
    constexpr int32_t START_TIME = 5 * SecondsAMinute;
    constexpr int32_t START_TIME_LEFT = 2 * SecondsAMinute;
    constexpr int32_t START_WAIT = 10;
    constexpr int32_t START_PERCENT = 50;
    /// <summary>What 1998's campaign gives the supply train that it has the player destroy, in meters a second.</summary>
    constexpr int32_t START_TRAIN_SPEED = 8;

    /// <summary>The sides a building can go to, as the box lists them.</summary>
    constexpr std::array<int32_t, 4> MATCH_SIDES = {MCMapSide::Team1, MCMapSide::Team2, MCMapSide::Third,
                                                    MCMapSide::Neutral};
    constexpr std::array<int32_t, 3> SOLO_SIDES = {MCMapSide::Team1, MCMapSide::Team2, MCMapSide::Neutral};
    /// <summary>The choices of how many: all of them, or at least a number.</summary>
    constexpr int32_t ALL_OF_THEM = 0;
    constexpr int32_t AT_LEAST = 1;

    constexpr std::string_view NOT_ON_THE_MAP = "not on the map";

    std::vector<Kind<MCEventAsk>> asksOffered(const EventPartEdit::Where& where)
    {
        std::vector<Kind<MCEventAsk>> offered;
        std::ranges::copy_if(ASKS, std::back_inserter(offered),
                             [&where](const Kind<MCEventAsk>& ask)
                             {
                                 // Asked over and over, a chance would come true in a moment.
                                 return ask.kind == MCEventAsk::Chance  ? where.list == EventList::OnlyIf
                                        : ask.kind == MCEventAsk::AnyOf ? !where.isAmong
                                                                        : true;
                             });
        return offered;
    }

    std::vector<Kind<MCEventAct>> actsOffered(bool offersTrains)
    {
        std::vector<Kind<MCEventAct>> offered;
        std::ranges::copy_if(ACTS, std::back_inserter(offered), [offersTrains](const Kind<MCEventAct>& act)
                             { return offersTrains || act.kind != MCEventAct::TrainSpeed; });
        return offered;
    }

    /// <summary>The place of <paramref name="kind"/> among <paramref name="offered"/>; past the last for none.</summary>
    template <typename T> size_t placeOf(const auto& offered, T kind)
    {
        return static_cast<size_t>(std::ranges::find(offered, kind, &Kind<T>::kind) - offered.begin());
    }

    /// <summary>Whose things those of side <paramref name="side"/> are, by the words of the mission's text.</summary>
    std::string sideText(MCMissionKind kind, int32_t side)
    {
        const MCWords sides = SidesOf(kind);
        return side >= 0 && static_cast<size_t>(side) < sides.size()
                   ? MCCapital(std::string(sides[static_cast<size_t>(side)]))
                   : std::string();
    }

    std::vector<std::string> capitals(MCWords words)
    {
        std::vector<std::string> texts;
        std::ranges::transform(words, std::back_inserter(texts),
                               [](std::string_view word) { return MCCapital(std::string(word)); });
        return texts;
    }

    bool isDigit(char letter)
    {
        return letter >= '0' && letter <= '9';
    }

    /// <summary>
    /// Whether <paramref name="one"/> comes before <paramref name="other"/> in a list of names: by the alphabet, capitals
    /// or not, and "guard 2" before "guard 10".
    /// </summary>
    bool comesBefore(std::string_view one, std::string_view other)
    {
        size_t i = 0;
        size_t j = 0;

        while (i < one.size() && j < other.size())
        {
            if (isDigit(one[i]) && isDigit(other[j]))
            {
                const auto digits = [](std::string_view name, size_t& at)
                {
                    at = (std::min)(name.find_first_not_of('0', at), name.size());
                    const size_t start = at;
                    at += static_cast<size_t>(std::ranges::find_if_not(name.substr(at), isDigit) -
                                              name.substr(at).begin());
                    return name.substr(start, at - start);
                };

                const std::string_view first = digits(one, i);
                const std::string_view second = digits(other, j);

                if (first != second)
                {
                    return first.size() != second.size() ? first.size() < second.size() : first < second;
                }

                continue;
            }

            const std::string letters = Lower(std::string{one[i++], other[j++]});

            if (letters[0] != letters[1])
            {
                return letters[0] < letters[1];
            }
        }

        return one.size() - i < other.size() - j;
    }

    template <typename T> void addOnce(std::vector<T>& all, const T& one)
    {
        if (!std::ranges::contains(all, one))
        {
            all.push_back(one);
        }
    }

    /// <summary>The place of <paramref name="one"/> in <paramref name="all"/>; none when it isn't there.</summary>
    template <typename T> std::optional<int32_t> placeIn(const std::vector<T>& all, const T& one)
    {
        const auto found = std::ranges::find(all, one);
        return found != all.end() ? std::optional(static_cast<int32_t>(found - all.begin())) : std::nullopt;
    }

    const MCEventCondition& inside(const MCEventCondition& ask)
    {
        return ask.Ask == MCEventAsk::Not && ask.Among.size() == 1 ? ask.Among.front() : ask;
    }
}

std::string eventPartSentence(const EventPart& part, const MCMissionSource& mission)
{
    return std::visit([&mission](const auto& one) { return MCEventSentence(one, mission); }, part);
}

EventPartEdit::EventPartEdit(EditorMap& map, const MCMissionSource& mission, const Where& where,
                             std::optional<EventPart> part)
    : _map(map), _mission(mission), _where(where), _offersTrains(!mission.TrainCars.empty())
{
    if (!part.has_value())
    {
        // Its things need its kind, which an action's or a condition's own part says.
        _part = isAct() ? EventPart(MCEventAction{}) : EventPart(MCEventCondition{});
        _part = started(0);
    }
    else if (const auto* asked = std::get_if<MCEventCondition>(&*part); asked != nullptr)
    {
        _isNot = asked->Ask == MCEventAsk::Not;
        _part = inside(*asked);
    }
    else
    {
        _part = *part;
        // One the mission's text took the trains from since.
        _offersTrains = _offersTrains || act().Act == MCEventAct::TrainSpeed;
    }

    see();
}

bool EventPartEdit::canEdit(const EventPart& part, const Where& where)
{
    if (const auto* act = std::get_if<MCEventAction>(&part); act != nullptr)
    {
        return std::ranges::contains(ACTS, act->Act, &Kind<MCEventAct>::kind);
    }

    return std::ranges::contains(asksOffered(where), inside(std::get<MCEventCondition>(part)).Ask,
                                 &Kind<MCEventAsk>::kind);
}

std::vector<std::string_view> EventPartEdit::kinds() const
{
    std::vector<std::string_view> names;

    if (isAct())
    {
        std::ranges::transform(actsOffered(_offersTrains), std::back_inserter(names), &Kind<MCEventAct>::name);
    }
    else
    {
        std::ranges::transform(asksOffered(_where), std::back_inserter(names), &Kind<MCEventAsk>::name);
    }

    return names;
}

size_t EventPartEdit::kind() const
{
    return isAct() ? placeOf(ACTS, act().Act) : placeOf(asksOffered(_where), ask().Ask);
}

void EventPartEdit::setKind(size_t place)
{
    if (place == kind() || place >= kinds().size())
    {
        return;
    }

    _kept[kind()] = _part;
    const auto kept = _kept.find(place);
    _part = kept != _kept.end() ? kept->second : started(place);
    _badClock.reset();
    _typedCol.reset();
    _typedRow.reset();
    _pickMistake.clear();
    _seenThings.clear();
    _seenUnits.clear();
    see();
}

bool EventPartEdit::canBeNot() const
{
    return !isAct();
}

EventPart EventPartEdit::started(size_t place) const
{
    // An edit of the kind knows what the map has for it.
    EventPartEdit first(*this);
    const auto firstThing = [&first](std::vector<MCEventThing>& things)
    {
        if (const std::vector<MCEventThing> offered = first.offeredThings(); !offered.empty())
        {
            things = {offered.front()};
        }
        else if (first.wanted() == EventPick::Place)
        {
            // Any place will do: its cell is still to be said.
            things = {MCEventThing{}};
        }
    };

    // The only one there is.
    const auto onlyThing = [&first](std::vector<MCEventThing>& things)
    {
        if (const std::vector<MCEventThing> offered = first.offeredThings(); offered.size() == 1)
        {
            things = offered;
        }
    };

    const auto onlyUnit = [&first](std::vector<std::string>& units)
    {
        if (const std::vector<std::string> offered = first.offeredUnits(); offered.size() == 1)
        {
            units = offered;
        }
    };

    first._seenThings.clear();
    first._seenUnits.clear();

    if (isAct())
    {
        MCEventAction act{.Act = ACTS[place].kind};
        first._part = act;

        switch (act.Act)
        {
            case MCEventAct::Wait:
                act.Seconds = START_WAIT;
                break;
            case MCEventAct::Wake:
            case MCEventAct::BringIn:
                onlyUnit(act.Units);
                break;
            case MCEventAct::Side:
            {
                act.Side = MCMapSide::Team1;
                onlyThing(act.Things);
                break;
            }
            case MCEventAct::Damage:
            {
                act.Number = START_PERCENT;
                onlyThing(act.Things);
                break;
            }
            case MCEventAct::Destroy:
            case MCEventAct::Capture:
            case MCEventAct::Gate:
                onlyThing(act.Things);
                break;
            case MCEventAct::Reveal:
            case MCEventAct::Strike:
                firstThing(act.Things);
                break;
            case MCEventAct::Earthquake:
            {
                act.Within = MCEventLimit::QuakeWithinStart;
                act.Number = MCEventLimit::Strength;
                firstThing(act.Things);
                break;
            }
            case MCEventAct::TrainSpeed:
                act.Number = START_TRAIN_SPEED;
                break;
            case MCEventAct::Objective:
            case MCEventAct::Marker:
            {
                const auto offered = first.offeredObjectives();
                // One that waits for an event to decide it, if there is one.
                const auto waiting = std::ranges::find_if(offered,
                                                          [this](const std::pair<int32_t, int32_t>& one)
                                                          {
                                                              const std::vector<MCMissionObjective>& of =
                                                                  _mission.Objectives[static_cast<size_t>(one.second)];
                                                              return of[static_cast<size_t>(one.first) - 1].Do ==
                                                                     MCObjectiveKind::ByEvents;
                                                          });

                if (!offered.empty())
                {
                    const bool isWaiting = act.Act == MCEventAct::Objective && waiting != offered.end();
                    const std::pair<int32_t, int32_t> one = isWaiting ? *waiting : offered.front();
                    act.Number = one.first;
                    act.Team = isMatch() ? std::optional(one.second) : std::nullopt;
                }

                break;
            }
            default:
                break;
        }

        return act;
    }

    MCEventCondition ask{.Ask = asksOffered(_where)[place].kind};
    first._part = ask;

    switch (ask.Ask)
    {
        case MCEventAsk::Time:
            ask.Seconds = START_TIME;
            break;
        case MCEventAsk::TimeLeft:
            ask.Seconds = START_TIME_LEFT;
            break;
        case MCEventAsk::Captured:
            firstThing(ask.Things);
            break;
        case MCEventAsk::Destroyed:
            onlyThing(ask.Things);
            break;
        case MCEventAsk::Damaged:
        {
            ask.Number = START_PERCENT;
            firstThing(ask.Things);
            break;
        }
        case MCEventAsk::Near:
        {
            ask.Number = 1;
            ask.Force = MCEventForce::First;
            firstThing(ask.Things);
            break;
        }
        case MCEventAsk::UnitsLeft:
            ask.Force = MCEventForce::Second;
            break;
        case MCEventAsk::Fighting:
        {
            ask.Number = 1;
            onlyUnit(ask.Units);
            break;
        }
        case MCEventAsk::After:
        {
            // The one before it in the list, as events mostly follow each other.
            const std::vector<std::string> offered = first.offeredEvents();
            ask.Event = offered.empty()
                            ? std::string()
                            : offered[_where.event > 0 ? (std::min)(_where.event - 1, offered.size() - 1) : 0];
            break;
        }
        case MCEventAsk::Objective:
        {
            if (const auto offered = first.offeredObjectives(); !offered.empty())
            {
                ask.Number = offered.front().first;
                ask.Team = offered.front().second;
            }

            break;
        }
        case MCEventAsk::Chance:
            ask.Number = START_PERCENT;
            break;
        default:
            break;
    }

    return ask;
}

EventSetting EventPartEdit::placeSetting(std::string caption) const
{
    EventSetting setting{.id = EventSettingId::Place, .caption = std::move(caption), .pick = wanted()};
    const std::vector<MCEventThing> offered = offeredThings();
    const NamedBuildings buildings = namedBuildings();

    for (const MCEventThing& thing : offered)
    {
        const EventName named = nameOf(thing, buildings);
        setting.choices.push_back(named.type.empty() || named.name.starts_with(named.type)
                                      ? named.name
                                      : std::format("{} ({})", named.name, named.type));
    }

    if (wanted() == EventPick::Place || wanted() == EventPick::BuildingOrWall)
    {
        setting.choices.emplace_back(wanted() == EventPick::Place ? "A place by its cell"
                                                                  : "A wall or bridge by its cell");
    }

    if (!things().empty())
    {
        setting.value = things().front().Name.empty() ? std::optional(static_cast<int32_t>(offered.size()))
                                                      : placeIn(offered, things().front());
    }

    return setting;
}

EventSetting EventPartEdit::thingsSetting(std::string caption) const
{
    EventSetting setting{.id = EventSettingId::Things,
                         .kind = EventSettingKind::Names,
                         .caption = std::move(caption),
                         .pick = wanted(),
                         .nothing = isAct() && act().Act == MCEventAct::Gate
                                        ? "No gate has a name yet. Pick one on the map."
                                        : "No building has a name yet. Pick one on the map."};
    std::ranges::transform(offeredThings(), std::back_inserter(setting.names),
                           [this, buildings = namedBuildings()](const MCEventThing& thing)
                           { return nameOf(thing, buildings); });
    return setting;
}

EventSetting EventPartEdit::unitsSetting() const
{
    const MCEventAct what = isAct() ? act().Act : MCEventAct::Wait;
    EventSetting setting{
        .id = EventSettingId::Units,
        .kind = EventSettingKind::Names,
        .caption = "Units",
        .pick = EventPick::Unit,
        .nothing = what == MCEventAct::Wake      ? "No unit is asleep. Choose Asleep until woken in a unit's settings."
                   : what == MCEventAct::BringIn ? "No unit is out of play. Choose Out of play in a unit's settings."
                                                 : "The map has no units yet."};
    std::ranges::transform(offeredUnits(), std::back_inserter(setting.names),
                           [this](const std::string& name) { return nameOfUnit(name); });
    return setting;
}

EventSetting EventPartEdit::forceSetting(std::string caption) const
{
    EventSetting setting{.id = EventSettingId::Force, .caption = std::move(caption)};
    const bool isCapture = ask().Ask == MCEventAsk::Captured;
    constexpr std::array<std::string_view, 3> SoloForces = {"The player", "The enemy", "The allies"};
    setting.choices = isMatch() ? capitals(MCEventWords::MatchForces)
                                : std::vector<std::string>(SoloForces.begin(), SoloForces.end());

    if (isCapture)
    {
        setting.choices.emplace_back("Anyone");
    }
    else
    {
        setting.choices.emplace_back("These units");
    }

    setting.value = ask().Force.value_or(static_cast<int32_t>(setting.choices.size()) - 1);
    return setting;
}

EventSetting EventPartEdit::numberSetting(std::string caption, int32_t least, int32_t most) const
{
    return {.id = EventSettingId::Number,
            .kind = EventSettingKind::Number,
            .caption = std::move(caption),
            .value = number(),
            .least = least,
            .most = most};
}

EventSetting EventPartEdit::withinSetting() const
{
    return {.id = EventSettingId::Within,
            .kind = EventSettingKind::Number,
            .caption = "Within (meters)",
            .value = isAct() ? act().Within : ask().Within,
            .least = 1,
            .most = MCEventLimit::Within};
}

EventSetting EventPartEdit::clockSetting(std::string caption, int32_t least) const
{
    return {.id = EventSettingId::Clock,
            .kind = EventSettingKind::Clock,
            .caption = std::move(caption),
            .value = seconds(),
            .least = least,
            .most = MCUnitEntry::Latest,
            .text = _badClock.value_or(MCUnitEntryTimeText(seconds()))};
}

EventSetting EventPartEdit::cellSetting(EventSettingId id, std::string caption,
                                        const std::optional<MCMapCell>& cell) const
{
    return {.id = id,
            .kind = EventSettingKind::Cell,
            .caption = std::move(caption),
            .col = cell.has_value() ? std::optional(cell->Col) : _typedCol,
            .row = cell.has_value() ? std::optional(cell->Row) : _typedRow};
}

EventSetting EventPartEdit::objectiveSetting() const
{
    EventSetting setting{.id = EventSettingId::Objective, .caption = "Objective"};
    const auto offered = offeredObjectives();
    std::ranges::transform(offered, std::back_inserter(setting.choices), [this](const std::pair<int32_t, int32_t>& one)
                           { return MCCapital(MCObjectiveName(_mission, one.first, one.second)); });
    const int32_t team = isAct() ? act().Team.value_or(0) : ask().Team;
    setting.value = placeIn(offered, std::pair(number(), team));
    return setting;
}

EventSetting EventPartEdit::stateSetting(std::string caption, std::vector<std::string> choices) const
{
    return {
        .id = EventSettingId::State, .caption = std::move(caption), .choices = std::move(choices), .value = state()};
}

EventSetting EventPartEdit::teamSetting() const
{
    EventSetting setting{.id = EventSettingId::Team, .caption = "To", .choices = {"Both teams"}};
    std::ranges::copy(capitals(MCMissionWords::Teams), std::back_inserter(setting.choices));
    setting.value = act().Team.has_value() ? *act().Team + 1 : 0;
    return setting;
}

EventSetting EventPartEdit::shownSetting() const
{
    return {.id = EventSettingId::Team,
            .caption = "To",
            .choices = {"The player", "The enemy"},
            .value = act().Team == std::optional(MCEventForce::Second) ? 1 : 0};
}

EventSetting EventPartEdit::trainSetting() const
{
    EventSetting setting{.id = EventSettingId::Train, .caption = "Train"};
    const std::vector<int32_t> offered = offeredTrains();
    std::ranges::transform(offered, std::back_inserter(setting.choices),
                           [](int32_t train) { return std::format("Train {}", train); });
    setting.value = placeIn(offered, act().Train);
    return setting;
}

void EventPartEdit::addPlace(std::vector<EventSetting>& settings, std::string caption) const
{
    settings.push_back(placeSetting(std::move(caption)));

    if (!things().empty() && things().front().Name.empty())
    {
        settings.push_back(cellSetting(EventSettingId::PlaceCell, "Column and row", things().front().Cell));
    }
}

void EventPartEdit::addHowMany(std::vector<EventSetting>& settings, size_t named) const
{
    const bool isAll = number() == 0;
    settings.push_back({.id = EventSettingId::HowMany,
                        .caption = "How many",
                        .choices = {"All of them", "At least this many"},
                        .value = isAll ? ALL_OF_THEM : AT_LEAST});

    if (!isAll)
    {
        settings.push_back(numberSetting("At least", 1, named > 0 ? static_cast<int32_t>(named) : MCEventLimit::Units));
    }
}

std::vector<EventSetting> EventPartEdit::settings() const
{
    return isAct() ? actionSettings() : conditionSettings();
}

std::vector<EventSetting> EventPartEdit::conditionSettings() const
{
    std::vector<EventSetting> settings;

    switch (ask().Ask)
    {
        case MCEventAsk::Time:
            settings.push_back(clockSetting("Minutes and seconds since the start", 0));
            break;
        case MCEventAsk::TimeLeft:
            settings.push_back(clockSetting("Minutes and seconds left", 0));
            break;
        case MCEventAsk::Captured:
        {
            addPlace(settings, "Building");
            settings.push_back(forceSetting("Captured by"));
            break;
        }
        case MCEventAsk::Destroyed:
        {
            settings.push_back(thingsSetting("Buildings, walls and bridges"));
            addHowMany(settings, (std::max)(things().size(), size_t{1}));
            break;
        }
        case MCEventAsk::Damaged:
        {
            addPlace(settings, "Building, wall or bridge");
            settings.push_back(numberSetting("Damage (%)", 1, MCMissionLimit::Percent));
            break;
        }
        case MCEventAsk::Near:
        case MCEventAsk::UnitsLeft:
        {
            const bool isNear = ask().Ask == MCEventAsk::Near;

            if (isNear)
            {
                addPlace(settings, "Place");
                settings.push_back(withinSetting());
            }

            settings.push_back(forceSetting("Whose units"));
            const bool isNamed = !ask().Force.has_value();

            if (isNamed)
            {
                settings.push_back(unitsSetting());
            }

            if (isNear)
            {
                addHowMany(settings, isNamed ? (std::max)(units().size(), size_t{1}) : 0);
            }
            else
            {
                settings.push_back(numberSetting("Left at most", 0, MCEventLimit::Units));
            }

            break;
        }
        case MCEventAsk::Fighting:
        {
            settings.push_back(unitsSetting());
            addHowMany(settings, (std::max)(units().size(), size_t{1}));
            break;
        }
        case MCEventAsk::After:
        {
            const std::vector<std::string> events = offeredEvents();
            settings.push_back({.id = EventSettingId::Event,
                                .caption = "Event",
                                .choices = events,
                                .value = placeIn(events, ask().Event)});
            settings.push_back({.id = EventSettingId::Seconds,
                                .kind = EventSettingKind::Number,
                                .caption = "Seconds after it began",
                                .value = seconds(),
                                .least = 0,
                                .most = MCMissionLimit::DelaySeconds});
            break;
        }
        case MCEventAsk::Objective:
        {
            settings.push_back(objectiveSetting());
            settings.push_back(stateSetting("It is", capitals(MCEventWords::Done)));
            break;
        }
        case MCEventAsk::Chance:
            settings.push_back(numberSetting("Chance (%)", 1, MCMissionLimit::Percent));
            break;
        case MCEventAsk::AnyOf:
            settings.push_back({.id = EventSettingId::Among,
                                .kind = EventSettingKind::Parts,
                                .caption = _isNot ? "None of these may be so" : "One of these is enough"});
            break;
        case MCEventAsk::Not:
            break;
    }

    return settings;
}

std::vector<EventSetting> EventPartEdit::actionSettings() const
{
    std::vector<EventSetting> settings;
    // A solo mission has one player to tell.
    const auto addTeam = [this, &settings]
    {
        if (isMatch())
        {
            settings.push_back(teamSetting());
        }
    };

    switch (act().Act)
    {
        case MCEventAct::Wait:
            settings.push_back(clockSetting("Minutes and seconds", 1));
            break;
        case MCEventAct::Wake:
        case MCEventAct::BringIn:
            settings.push_back(unitsSetting());
            break;
        case MCEventAct::Say:
        {
            settings.push_back({.id = EventSettingId::Line,
                                .kind = EventSettingKind::Text,
                                .caption = "Message",
                                .most = static_cast<int32_t>(MCEventLimit::Line),
                                .text = act().Line});
            addTeam();
            break;
        }
        case MCEventAct::Voice:
        {
            settings.push_back(stateSetting("The voice says", capitals(MCEventWords::Voices)));
            addTeam();
            break;
        }
        case MCEventAct::Alarm:
            settings.push_back(stateSetting("The alarm", {"Sounds", "Stops"}));
            break;
        case MCEventAct::Destroy:
            settings.push_back(thingsSetting("Buildings, walls and bridges"));
            break;
        case MCEventAct::Damage:
        {
            settings.push_back(thingsSetting("Buildings, walls and bridges"));
            settings.push_back(numberSetting("Damage (%)", 1, MCMissionLimit::Percent));
            break;
        }
        case MCEventAct::Side:
        {
            settings.push_back(thingsSetting("Buildings"));
            std::vector<std::string> sides;
            std::ranges::transform(sidesOffered(), std::back_inserter(sides),
                                   [this](int32_t side) { return sideText(_mission.Kind, side); });
            settings.push_back(stateSetting("Side", std::move(sides)));
            break;
        }
        case MCEventAct::Capture:
        {
            settings.push_back(thingsSetting("Buildings"));
            settings.push_back(stateSetting("Capture is", capitals(MCEventWords::Allowed)));
            break;
        }
        case MCEventAct::Gate:
        {
            settings.push_back(thingsSetting("Gates"));
            settings.push_back(stateSetting("The gates", {"Stay open", "Stay closed", "Open and close by themselves"}));
            break;
        }
        case MCEventAct::Objective:
        {
            settings.push_back(objectiveSetting());
            settings.push_back(stateSetting("It is", capitals(MCEventWords::Done)));
            break;
        }
        case MCEventAct::Reveal:
        {
            addPlace(settings, "Place");
            settings.push_back(withinSetting());
            settings.push_back(isMatch() ? teamSetting() : shownSetting());
            break;
        }
        case MCEventAct::Marker:
        {
            settings.push_back(objectiveSetting());
            settings.push_back(cellSetting(EventSettingId::MarkerCell, "The marker's new column and row", act().At));
            break;
        }
        case MCEventAct::Strike:
        {
            addPlace(settings, "Place");
            settings.push_back(stateSetting("Artillery", {"Large", "Small"}));
            break;
        }
        case MCEventAct::Earthquake:
        {
            addPlace(settings, "Place");
            settings.push_back(withinSetting());
            settings.push_back(numberSetting("Strength (%)", 1, MCEventLimit::Strength));
            break;
        }
        case MCEventAct::TrainSpeed:
        {
            settings.push_back(trainSetting());
            settings.push_back(numberSetting("Speed (meters a second)", 0, MCEventLimit::TrainSpeed));
            break;
        }
        case MCEventAct::Orders:
            break;
    }

    return settings;
}

void EventPartEdit::setValue(EventSettingId id, std::optional<int32_t> value)
{
    _pickMistake.clear();
    const int32_t chosen = value.value_or(-1);
    const auto place = static_cast<size_t>(chosen);

    switch (id)
    {
        case EventSettingId::Place:
        {
            _typedCol.reset();
            _typedRow.reset();

            if (const std::vector<MCEventThing> offered = offeredThings(); place < offered.size())
            {
                things() = {offered[place]};
            }
            else if (place == offered.size() && (things().empty() || !things().front().Name.empty()))
            {
                things() = {MCEventThing{}};
            }

            break;
        }
        case EventSettingId::Force:
        {
            if (const auto forces = static_cast<int32_t>(ForcesOf(_mission.Kind).size()); chosen >= 0)
            {
                ask().Force = chosen < forces ? std::optional(chosen) : std::nullopt;
            }

            break;
        }
        case EventSettingId::HowMany:
            number() = chosen == ALL_OF_THEM ? 0 : 1;
            break;
        case EventSettingId::Number:
        {
            // 0 is all of them where the text has so many: a field without a number isn't that.
            const bool isCount = std::ranges::contains(settings(), EventSettingId::HowMany, &EventSetting::id);
            number() = isCount && chosen == 0 ? -1 : chosen;
            break;
        }
        case EventSettingId::Within:
            (isAct() ? act().Within : ask().Within) = chosen;
            break;
        case EventSettingId::Seconds:
            seconds() = chosen;
            break;
        case EventSettingId::Event:
        {
            if (const std::vector<std::string> offered = offeredEvents(); place < offered.size())
            {
                ask().Event = offered[place];
            }

            break;
        }
        case EventSettingId::Objective:
        {
            if (const auto offered = offeredObjectives(); place < offered.size())
            {
                number() = offered[place].first;

                if (!isAct())
                {
                    ask().Team = offered[place].second;
                }
                else if (isMatch())
                {
                    act().Team = offered[place].second;
                }
            }

            break;
        }
        case EventSettingId::State:
        {
            if (chosen >= 0)
            {
                setState(chosen);
            }

            break;
        }
        case EventSettingId::Team:
            // A solo mission's has no line for both: its first is the player, whom it is for without one.
            act().Team = chosen > 0 ? std::optional(isMatch() ? chosen - 1 : chosen) : std::nullopt;
            break;
        case EventSettingId::Train:
        {
            if (const std::vector<int32_t> offered = offeredTrains(); place < offered.size())
            {
                act().Train = offered[place];
            }

            break;
        }
        default:
            break;
    }
}

void EventPartEdit::setText(EventSettingId id, const std::string& text)
{
    _pickMistake.clear();

    if (id == EventSettingId::Line)
    {
        act().Line = text;
    }
    else if (id == EventSettingId::Clock)
    {
        // No time at all is one too, which MCUnitEntryTimeOf doesn't take.
        const std::optional<int32_t> time = text == ZeroTime ? 0 : MCUnitEntryTimeOf(text);
        seconds() = time.value_or(seconds());
        _badClock = time.has_value() ? std::nullopt : std::optional(text);
    }
}

void EventPartEdit::setTicked(EventSettingId id, size_t name, bool isTicked)
{
    _pickMistake.clear();
    const auto set = [name, isTicked](auto& named, const auto& offered)
    {
        if (name < offered.size())
        {
            std::erase(named, offered[name]);

            if (isTicked)
            {
                named.push_back(offered[name]);
            }
        }
    };

    if (id == EventSettingId::Units)
    {
        set(units(), offeredUnits());
    }
    else
    {
        set(things(), offeredThings());
    }
}

void EventPartEdit::setCell(EventSettingId id, std::optional<int32_t> col, std::optional<int32_t> row)
{
    _pickMistake.clear();
    std::optional<MCMapCell> cell;

    if (col.has_value() && row.has_value())
    {
        cell = MCMapCell{.Col = *col, .Row = *row};
        col.reset();
        row.reset();
    }

    _typedCol = col;
    _typedRow = row;

    if (id == EventSettingId::MarkerCell)
    {
        act().At = cell;
    }
    else
    {
        things() = {MCEventThing{.Name = {}, .Cell = cell}};
    }
}

void EventPartEdit::setPicked(EventSettingId id, const MCMapCell& cell)
{
    _pickMistake.clear();

    if (!_map.isCellInGrid(cell.Col, cell.Row))
    {
        _pickMistake = "That is off the map.";
        return;
    }

    if (id == EventSettingId::MarkerCell || id == EventSettingId::PlaceCell)
    {
        setCell(id, cell.Col, cell.Row);
        return;
    }

    if (id == EventSettingId::Units)
    {
        const EditorObject* const there = _map.moverAt(cell.Col, cell.Row);
        const auto unit = there != nullptr ? _mission.FindUnit(there->name) : std::nullopt;

        if (!unit.has_value())
        {
            _pickMistake = "No unit stands there.";
        }
        else if (!isFit(unit->get()))
        {
            _pickMistake = std::format("{} {}.", there->name, act().Act == MCEventAct::Wake ? NOT_ASLEEP : IN_PLAY);
        }
        else
        {
            addOnce(units(), there->name);
            see();
        }

        return;
    }

    if (EditorObject* building = buildingOn(_map, cell); building != nullptr)
    {
        if (const std::string why = unfit(*building); !why.empty())
        {
            _pickMistake = std::format("{} {}.", objectTypeName(building->id), why);
            return;
        }

        // Not by a name an event, or this part of one, has for a building that is gone. Nor one of the map's own events,
        // which are back when the box is cancelled or its changes are undone.
        std::vector<std::string> meant = MCNamesInEvents(_mission.Events);
        std::ranges::move(MCNamesInEvents(_map.events), std::back_inserter(meant));
        std::ranges::transform(things(), std::back_inserter(meant), &MCEventThing::Name);
        tick({.Name = nameBuilding(_map, *building, meant), .Cell = std::nullopt});
    }
    else if (wanted() == EventPick::Place ||
             (wanted() == EventPick::BuildingOrWall && _map.wallAtCell(cell.Col, cell.Row) != OVERLAY_NONE))
    {
        tick({.Name = {}, .Cell = cell});
    }
    else
    {
        _pickMistake = "No building stands there.";
    }
}

void EventPartEdit::tick(const MCEventThing& thing)
{
    if (isAtOnePlace())
    {
        things() = {thing};
    }
    else
    {
        addOnce(things(), thing);
    }

    see();
}

std::vector<std::string> EventPartEdit::among() const
{
    std::vector<std::string> sentences;

    if (!isAct())
    {
        std::ranges::transform(ask().Among, std::back_inserter(sentences),
                               [this](const MCEventCondition& one) { return MCEventSentence(one, _mission); });
    }

    return sentences;
}

bool EventPartEdit::canAddAmong() const
{
    return ask().Among.size() < MCEventLimit::Conditions;
}

bool EventPartEdit::canEditAmong(size_t line) const
{
    return line < ask().Among.size() && canEdit(ask().Among[line], {_where.list, _where.event, true});
}

EventPartEdit EventPartEdit::editAmong(std::optional<size_t> line) const
{
    return EventPartEdit(_map, _mission, {_where.list, _where.event, true},
                         line.has_value() ? std::optional<EventPart>(ask().Among[*line]) : std::nullopt);
}

void EventPartEdit::setAmong(std::optional<size_t> line, const EventPart& part)
{
    const auto& one = std::get<MCEventCondition>(part);

    if (line.has_value())
    {
        ask().Among[*line] = one;
    }
    else
    {
        ask().Among.push_back(one);
    }
}

void EventPartEdit::removeAmong(size_t line)
{
    ask().Among.erase(ask().Among.begin() + static_cast<std::ptrdiff_t>(line));
}

std::string EventPartEdit::mistake() const
{
    if (!_pickMistake.empty())
    {
        return _pickMistake;
    }

    for (const EventSetting& setting : settings())
    {
        if (std::string what = mistakeOf(setting); !what.empty())
        {
            return what;
        }
    }

    return {};
}

std::string EventPartEdit::mistakeOf(const EventSetting& setting) const
{
    // A caption without its measure.
    const std::string name = setting.caption.substr(0, setting.caption.find(" ("));

    switch (setting.kind)
    {
        case EventSettingKind::Choice:
        {
            if (setting.value.has_value())
            {
                return {};
            }

            switch (setting.id)
            {
                case EventSettingId::Event:
                    return setting.choices.empty() ? "There is no other event yet." : "Choose an event.";
                case EventSettingId::Objective:
                    return setting.choices.empty() ? "The mission has no objectives yet." : "Choose an objective.";
                case EventSettingId::Train:
                    return setting.choices.empty() ? "The mission has no trains." : "Choose a train.";
                default:
                    return "Choose a building, or pick one on the map.";
            }
        }
        case EventSettingKind::Number:
        {
            return setting.value.value_or(setting.least - 1) >= setting.least && *setting.value <= setting.most
                       ? std::string()
                   : setting.least == setting.most
                       ? std::format("{}: there is only {}.", name, setting.most)
                       : std::format("{}: type a number from {} to {}.", name, setting.least, setting.most);
        }
        case EventSettingKind::Clock:
            return _badClock.has_value() || seconds() < setting.least ? "Type minutes and seconds, as 2:30."
                                                                      : std::string();
        case EventSettingKind::Text:
            return setting.text.empty() ? "Type the message." : std::string();
        case EventSettingKind::Names:
        {
            const auto ticked = static_cast<size_t>(std::ranges::count(setting.names, true, &EventName::isTicked));

            if (setting.names.empty())
            {
                return setting.nothing;
            }

            return ticked == 0 ? (setting.id == EventSettingId::Units ? "Tick a unit." : "Tick a building.")
                   : ticked > MCEventLimit::Things ? std::format("Tick {} at most.", MCEventLimit::Things)
                                                   : std::string();
        }
        case EventSettingKind::Cell:
        {
            if (!setting.col.has_value() || !setting.row.has_value())
            {
                return "Type a column and a row, or pick the place on the map.";
            }

            const bool isInGrid = _map.isCellInGrid(*setting.col, *setting.row);

            if (!isInGrid)
            {
                return "That place is off the map.";
            }

            return setting.id == EventSettingId::PlaceCell && wanted() == EventPick::BuildingOrWall &&
                           _map.wallAtCell(*setting.col, *setting.row) == OVERLAY_NONE
                       ? "There is no wall or bridge there."
                       : std::string();
        }
        case EventSettingKind::Parts:
            return ask().Among.empty() ? "Add a condition." : std::string();
    }

    return {};
}

EventPart EventPartEdit::part() const
{
    if (isAct())
    {
        return _part;
    }

    MCEventCondition asked = ask();

    // Units ticked before a side was chosen stay ticked here, but the condition isn't about them.
    if (asked.Force.has_value())
    {
        asked.Units.clear();
    }

    if (_isNot)
    {
        return MCEventCondition{.Ask = MCEventAsk::Not, .Among = {std::move(asked)}};
    }

    return asked;
}

EventPick EventPartEdit::wanted() const
{
    if (isAct())
    {
        switch (act().Act)
        {
            case MCEventAct::Reveal:
            case MCEventAct::Strike:
            case MCEventAct::Earthquake:
                return EventPick::Place;
            case MCEventAct::Destroy:
            case MCEventAct::Damage:
                return EventPick::BuildingOrWall;
            case MCEventAct::Capture:
                return EventPick::Capturable;
            default:
                return EventPick::Building;
        }
    }

    switch (ask().Ask)
    {
        case MCEventAsk::Near:
            return EventPick::Place;
        case MCEventAsk::Captured:
            return EventPick::Capturable;
        default:
            return EventPick::BuildingOrWall;
    }
}

std::string EventPartEdit::unfit(const EditorObject& object) const
{
    switch (wanted())
    {
        case EventPick::Capturable:
            return objectLibrary->isCapturable(object.id) ? "" : "can't be captured";
        case EventPick::BuildingOrWall:
            return objectLibrary->isDestroyable(object.id) ? "" : "can't be destroyed";
        default:
            return isAct() && act().Act == MCEventAct::Gate && objectIdClass(object.id) != OBJECT_CLASS_GATE
                       ? "isn't a gate"
                       : "";
    }
}

EventPartEdit::NamedBuildings EventPartEdit::namedBuildings() const
{
    NamedBuildings buildings;

    for (const EditorObject* object : _map.objects)
    {
        buildings.try_emplace(object->name, object);
    }

    return buildings;
}

bool EventPartEdit::isAtOnePlace() const
{
    return isAct()
               ? act().Act == MCEventAct::Reveal || act().Act == MCEventAct::Strike ||
                     act().Act == MCEventAct::Earthquake
               : ask().Ask == MCEventAsk::Captured || ask().Ask == MCEventAsk::Damaged || ask().Ask == MCEventAsk::Near;
}

std::vector<MCEventThing> EventPartEdit::offeredThings() const
{
    std::vector<MCEventThing> offered;

    for (const EditorObject* object : _map.objects)
    {
        if (!object->name.empty() && buildingOn(_map, {.Col = object->cellCol, .Row = object->cellRow}) == object &&
            unfit(*object).empty())
        {
            offered.push_back({.Name = object->name, .Cell = std::nullopt});
        }
    }

    std::ranges::sort(offered, comesBefore, &MCEventThing::Name);

    for (const MCEventThing& thing : _seenThings)
    {
        // The cell of one place has fields of its own.
        if (!thing.Name.empty() || (thing.Cell.has_value() && !isAtOnePlace()))
        {
            addOnce(offered, thing);
        }
    }

    return offered;
}

bool EventPartEdit::isFit(const MCMissionUnitSource& unit) const
{
    return !isAct() || unit.Entry == (act().Act == MCEventAct::Wake ? MCUnitEntry::Asleep : MCUnitEntry::OutOfPlay);
}

std::vector<std::string> EventPartEdit::offeredUnits() const
{
    std::vector<std::string> offered;

    for (const MCMissionUnitSource& unit : _mission.Units)
    {
        if (isFit(unit))
        {
            offered.push_back(unit.Name);
        }
    }

    std::ranges::sort(offered, comesBefore);
    std::ranges::for_each(_seenUnits, [&offered](const std::string& name) { addOnce(offered, name); });
    return offered;
}

std::vector<std::string> EventPartEdit::offeredEvents() const
{
    std::vector<std::string> offered;

    for (size_t event = 0; event < _mission.Events.size(); event++)
    {
        if (event != _where.event)
        {
            offered.push_back(_mission.Events[event].Name);
        }
    }

    return offered;
}

std::vector<int32_t> EventPartEdit::offeredTrains() const
{
    std::vector<int32_t> offered;
    std::ranges::for_each(_mission.TrainCars,
                          [&offered](const MCMissionTrainCar& car) { addOnce(offered, car.Train); });
    std::ranges::sort(offered);
    return offered;
}

std::vector<std::pair<int32_t, int32_t>> EventPartEdit::offeredObjectives() const
{
    std::vector<std::pair<int32_t, int32_t>> offered;

    for (size_t team = 0; team < (isMatch() ? _mission.Objectives.size() : 1); team++)
    {
        for (size_t place = 0; place < _mission.Objectives[team].size(); place++)
        {
            offered.emplace_back(static_cast<int32_t>(place) + 1, static_cast<int32_t>(team));
        }
    }

    return offered;
}

EventName EventPartEdit::nameOf(const MCEventThing& thing, const NamedBuildings& buildings) const
{
    EventName named{.name = thing.Name, .isTicked = std::ranges::contains(things(), thing)};

    if (thing.Cell.has_value())
    {
        named.name = std::format("[{}, {}]", thing.Cell->Col, thing.Cell->Row);
        named.type = "Wall or bridge";
    }
    else if (const auto found = buildings.find(thing.Name); found == buildings.end())
    {
        named.type = NOT_ON_THE_MAP;
    }
    else
    {
        const EditorObject& object = *found->second;
        const std::string why = unfit(object);
        named.type = why.empty() ? std::string(objectTypeName(object.id)) : why;
        named.side = sideText(_mission.Kind, object.side);
    }

    return named;
}

EventName EventPartEdit::nameOfUnit(const std::string& name) const
{
    EventName named{.name = name, .isTicked = std::ranges::contains(units(), name)};

    if (const auto unit = _mission.FindUnit(name); unit.has_value())
    {
        named.type = unit->get().Type;
        named.side = sideText(_mission.Kind, unit->get().Side);
    }
    else
    {
        named.type = NOT_ON_THE_MAP;
    }

    return named;
}

void EventPartEdit::see()
{
    std::ranges::for_each(things(), [this](const MCEventThing& thing) { addOnce(_seenThings, thing); });
    std::ranges::for_each(units(), [this](const std::string& name) { addOnce(_seenUnits, name); });
}

int32_t EventPartEdit::state() const
{
    if (!isAct())
    {
        return ask().IsDone ? 0 : 1;
    }

    switch (act().Act)
    {
        case MCEventAct::Voice:
            return act().Number;
        case MCEventAct::Gate:
            return static_cast<int32_t>(act().Gate);
        case MCEventAct::Side:
        {
            const std::span<const int32_t> sides = sidesOffered();
            return static_cast<int32_t>(std::ranges::find(sides, act().Side) - sides.begin());
        }
        default:
            return act().IsFirst ? 0 : 1;
    }
}

void EventPartEdit::setState(int32_t choice)
{
    if (!isAct())
    {
        ask().IsDone = choice == 0;
        return;
    }

    switch (act().Act)
    {
        case MCEventAct::Voice:
            act().Number = choice;
            break;
        case MCEventAct::Gate:
            act().Gate = static_cast<MCGateState>(choice);
            break;
        case MCEventAct::Side:
            act().Side = sidesOffered()[static_cast<size_t>(choice)];
            break;
        default:
            act().IsFirst = choice == 0;
            break;
    }
}

std::span<const int32_t> EventPartEdit::sidesOffered() const
{
    return isMatch() ? std::span<const int32_t>(MATCH_SIDES) : std::span<const int32_t>(SOLO_SIDES);
}
