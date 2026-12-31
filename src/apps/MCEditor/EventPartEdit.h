#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "EventFindings.h"
#include "mission/MCMissionEvents.h"
#include "mission/MCMissionSource.h"

class EditorMap;
class EditorObject;

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): a condition or an action of an event as the Events box
// changes it, without its windows (EventPartDialog): what kinds there are, the settings the picked one has, what the map
// has to choose from for each, and what is still wrong. All of its texts are in UTF-8.

/// <summary>A condition or an action.</summary>
using EventPart = std::variant<MCEventCondition, MCEventAction>;

/// <summary>What a part is, in a sentence without its full stop (mission/MCEventSentence.h).</summary>
std::string eventPartSentence(const EventPart& part, const MCMissionSource& mission);

/// <summary>A setting of a part.</summary>
enum class EventSettingId : int32_t
{
    /// <summary>One building, or a place; and its cell where it is no building.</summary>
    Place,
    PlaceCell,
    Things,
    /// <summary>Whose capture or units; and the units named.</summary>
    Force,
    Units,
    /// <summary>All of them or so many; and how many.</summary>
    HowMany,
    Number,
    Within,
    Clock,
    Seconds,
    Event,
    Objective,
    /// <summary>Which of two or three things it is: done or failed, on or off, open or closed.</summary>
    State,
    Line,
    Team,
    Train,
    MarkerCell,
    /// <summary>What "any of these" has.</summary>
    Among,
    // A solo mission's alone.
    /// <summary>The name of a switch, a counter or a timer.</summary>
    Kept,
    /// <summary>What a marker goes with, a building's picture comes from, or is destroyed.</summary>
    Source,
    /// <summary>The unit that a marker follows.</summary>
    Follow,
    Cars,
    Compare,
    Loss,
    Change,
    /// <summary>Whose strike it is, the seconds until it falls, and how far from its place.</summary>
    Caller,
    Fall,
    Scatter,
    /// <summary>Which units count.</summary>
    Awake,
    /// <summary>Whether a building that changes sides is a contact then.</summary>
    Contact,
    /// <summary>Whether units come in asleep.</summary>
    Asleep,
    /// <summary>Whether an objective has its own voice and music, and their numbers.</summary>
    OwnSounds,
    Spoken,
    Music,
    Salvage,
};

/// <summary>How a setting is changed.</summary>
enum class EventSettingKind : int32_t
{
    /// <summary>One of <see cref="EventSetting::choices"/>.</summary>
    Choice,
    /// <summary>A number from <see cref="EventSetting::least"/> to <see cref="EventSetting::most"/>.</summary>
    Number,
    /// <summary>Minutes and seconds, a text.</summary>
    Clock,
    Text,
    /// <summary>Any of <see cref="EventSetting::names"/>, each with a check box.</summary>
    Names,
    /// <summary>A column and a row.</summary>
    Cell,
    /// <summary>A list of conditions, changed in a box of their own.</summary>
    Parts,
    /// <summary>The parts that a building or a vehicle holds, set in a box of their own (<see cref="EventPartEdit::salvage"/>).</summary>
    Salvage,
};

/// <summary>What a setting's value may be picked from on the map.</summary>
enum class EventPick : int32_t
{
    None,
    /// <summary>A building, or a place where none stands.</summary>
    Place,
    Building,
    BuildingOrWall,
    Capturable,
    /// <summary>A building that can be captured, or a vehicle.</summary>
    Prize,
    Unit,
};

/// <summary>A building, wall or unit to choose.</summary>
struct EventName
{
    std::string name;
    /// <summary>What it is, and whose; what's wrong with it when it can't be meant.</summary>
    std::string type;
    std::string side;
    bool isTicked = false;

    bool operator==(const EventName&) const = default;
};

/// <summary>A setting of a part, with its value now.</summary>
struct EventSetting
{
    EventSettingId id = EventSettingId::Place;
    EventSettingKind kind = EventSettingKind::Choice;
    std::string caption;
    std::vector<std::string> choices;
    std::vector<EventName> names;
    /// <summary>The number, or the choice's place; none for no choice yet.</summary>
    std::optional<int32_t> value;
    int32_t least = 0;
    int32_t most = 0;
    std::string text;
    /// <summary>A Cell's column and row, as far as they are typed.</summary>
    std::optional<int32_t> col;
    std::optional<int32_t> row;
    EventPick pick = EventPick::None;
    /// <summary>What a list with nothing to choose says in its place.</summary>
    std::string nothing;

    bool operator==(const EventSetting&) const = default;
};

/// <summary>A condition or an action while a box changes it.</summary>
class EventPartEdit
{
public:
    /// <summary>Where a part is: what decides its kinds.</summary>
    struct Where
    {
        EventList list = EventList::When;
        /// <summary>The event it's of, by its place in the mission.</summary>
        size_t event = 0;
        /// <summary>How many lists of "any of these" and "all of these" it's in, one in the other.</summary>
        size_t depth = 0;
    };

    /// <summary>
    /// A new part of <paramref name="where"/>, or <paramref name="part"/>, of <paramref name="mission"/> as the box has it
    /// now, read off <paramref name="map"/>. Both stay while it does.
    /// </summary>
    EventPartEdit(EditorMap& map, const MCMissionSource& mission, const Where& where,
                  std::optional<EventPart> part = std::nullopt);

    /// <summary>
    /// Whether the box changes <paramref name="part"/>: not a kind it doesn't have here, nor a list inside "any of these".
    /// </summary>
    static bool canEdit(const EventPart& part, const Where& where);

    /// <summary>The list of the event it's in.</summary>
    EventList list() const { return _where.list; }

    /// <summary>The kinds to choose, most used first, and which it is.</summary>
    std::vector<std::string_view> kinds() const;
    size_t kind() const;
    /// <summary>Makes it the kind at <paramref name="place"/>, as it was when it was that, else with its starting values.</summary>
    void setKind(size_t place);

    /// <summary>Whether it's a condition, which may be turned round, and whether it is.</summary>
    bool canBeNot() const;
    bool isNot() const { return _isNot; }
    void setNot(bool isNot) { _isNot = isNot; }

    /// <summary>The settings its kind has with their values as they are, top to bottom.</summary>
    std::vector<EventSetting> settings() const;
    /// <summary>Sets a Choice's place or a Number, which may be out of its range: <see cref="mistake"/> says so.</summary>
    void setValue(EventSettingId id, std::optional<int32_t> value);
    /// <summary>Sets a Text, or what is typed for a Clock.</summary>
    void setText(EventSettingId id, const std::string& text);
    void setTicked(EventSettingId id, size_t name, bool isTicked);
    /// <summary>Sets a Cell's column and row as far as they are typed: with both it's a place.</summary>
    void setCell(EventSettingId id, std::optional<int32_t> col, std::optional<int32_t> row);
    /// <summary>
    /// Takes what stands on <paramref name="cell"/>, picked on the map for the setting: a building without a name is given
    /// one (nameBuilding). What can't be meant is said by <see cref="mistake"/>, until the next change.
    /// </summary>
    void setPicked(EventSettingId id, const MCMapCell& cell);

    /// <summary>"Any of these": its conditions' sentences, and changes to them.</summary>
    std::vector<std::string> among() const;
    bool canAddAmong() const;
    bool canEditAmong(size_t line) const;
    /// <summary>The edit of its condition <paramref name="line"/>, or of a new one.</summary>
    EventPartEdit editAmong(std::optional<size_t> line) const;
    void setAmong(std::optional<size_t> line, const EventPart& part);
    void removeAmong(size_t line);

    /// <summary>The parts that a building or a vehicle gets, and which of them does, for the salvage's own box.</summary>
    const std::vector<MCNamedCount>& salvage() const { return act().Parts; }
    void setSalvage(std::vector<MCNamedCount> parts) { act().Parts = std::move(parts); }
    std::string salvageOwner() const;

    /// <summary>What's still wrong, a sentence; empty for nothing.</summary>
    std::string mistake() const;
    EventPart part() const;
    /// <summary>What it is now, in a sentence without its full stop.</summary>
    std::string sentence() const { return eventPartSentence(part(), _mission); }

private:
    MCEventCondition& ask() { return std::get<MCEventCondition>(_part); }
    const MCEventCondition& ask() const { return std::get<MCEventCondition>(_part); }
    MCEventAction& act() { return std::get<MCEventAction>(_part); }
    const MCEventAction& act() const { return std::get<MCEventAction>(_part); }
    bool isAct() const { return _where.list == EventList::Do; }
    bool isMatch() const { return _mission.Kind == MCMissionKind::Match; }
    // What a condition and an action both have.
    std::vector<MCEventThing>& things() { return isAct() ? act().Things : ask().Things; }
    const std::vector<MCEventThing>& things() const { return isAct() ? act().Things : ask().Things; }
    std::vector<std::string>& units() { return isAct() ? act().Units : ask().Units; }
    const std::vector<std::string>& units() const { return isAct() ? act().Units : ask().Units; }
    int32_t& number() { return isAct() ? act().Number : ask().Number; }
    int32_t number() const { return isAct() ? act().Number : ask().Number; }
    int32_t& train() { return isAct() ? act().Train : ask().Train; }
    int32_t train() const { return isAct() ? act().Train : ask().Train; }
    int32_t& seconds() { return isAct() ? act().Seconds : ask().Seconds; }
    int32_t seconds() const { return isAct() ? act().Seconds : ask().Seconds; }

    /// <summary>The kind at <paramref name="place"/> with its starting values, what the map has first chosen.</summary>
    EventPart started(size_t place) const;

    // Its settings, one after the other.
    EventSetting placeSetting(std::string caption) const;
    EventSetting thingsSetting(std::string caption) const;
    EventSetting unitsSetting() const;
    EventSetting forceSetting(std::string caption) const;
    EventSetting numberSetting(std::string caption, int32_t least, int32_t most) const;
    EventSetting withinSetting() const;
    EventSetting clockSetting(std::string caption, int32_t least, int32_t most = MCUnitEntry::Latest) const;
    EventSetting cellSetting(EventSettingId id, std::string caption, const std::optional<MCMapCell>& cell) const;
    EventSetting objectiveSetting() const;
    EventSetting stateSetting(std::string caption, std::vector<std::string> choices) const;
    EventSetting teamSetting() const;
    /// <summary>To whom a solo mission shows a place.</summary>
    EventSetting shownSetting() const;
    EventSetting trainSetting() const;
    /// <summary>The name of a switch, counter or timer: an action's is typed, a condition's is one that an action has.</summary>
    EventSetting keptSetting() const;
    EventSetting carsSetting() const;
    EventSetting choiceSetting(EventSettingId id, std::string caption, std::vector<std::string> choices,
                               int32_t value) const;
    void addPlace(std::vector<EventSetting>& settings, std::string caption) const;
    void addHowMany(std::vector<EventSetting>& settings, size_t named) const;
    std::vector<EventSetting> conditionSettings() const;
    std::vector<EventSetting> actionSettings() const;
    /// <summary>Sets a setting that only a solo mission's kinds have.</summary>
    void setSoloValue(EventSettingId id, int32_t chosen);
    void setSource(int32_t chosen);

    /// <summary>What's wrong with <paramref name="setting"/>; empty for nothing.</summary>
    std::string mistakeOf(const EventSetting& setting) const;

    /// <summary>What its kind takes of the map's buildings.</summary>
    EventPick wanted() const;
    /// <summary>Why it can't be about <paramref name="object"/>, a word or two; empty when it can.</summary>
    std::string unfit(const EditorObject& object) const;
    /// <summary>The map's buildings by their names, for a list of them: the first where two have one name.</summary>
    using NamedBuildings = std::unordered_map<std::string_view, const EditorObject*>;
    NamedBuildings namedBuildings() const;
    /// <summary>Whether it's about one building or place, not a list of them.</summary>
    bool isAtOnePlace() const;
    /// <summary>What its list of buildings, or of units, has: the map's that fit, then those it has named itself.</summary>
    std::vector<MCEventThing> offeredThings() const;
    std::vector<std::string> offeredUnits() const;
    /// <summary>The vehicles that a side may capture, which hold parts.</summary>
    std::vector<std::string> offeredVehicles() const;
    /// <summary>Whether what something is near may be a unit, where that is then: in a solo mission.</summary>
    bool isNearAny() const;
    std::vector<std::string> unitsOnMap() const;
    /// <summary>Whether it can be about <paramref name="unit"/>: one asleep to wake, or one out of play to bring in.</summary>
    bool isFit(const MCMissionUnitSource& unit) const;
    std::vector<std::string> offeredEvents() const;
    /// <summary>The numbers of the mission's trains, and how many cars the one picked has.</summary>
    std::vector<int32_t> offeredTrains() const;
    int32_t carCount() const;
    /// <summary>The names of the switches, counters or timers that the mission's events have, and its own.</summary>
    std::vector<std::string> offeredKept() const;
    /// <summary>Whether it goes by a switch, a counter or a timer, and which.</summary>
    std::optional<MCEventAct> keptKind() const;
    std::string& kept() { return isAct() ? act().Named : ask().Event; }
    const std::string& kept() const { return isAct() ? act().Named : ask().Event; }
    /// <summary>The numbers and teams of the mission's objectives.</summary>
    std::vector<std::pair<int32_t, int32_t>> offeredObjectives() const;
    EventName nameOf(const MCEventThing& thing, const NamedBuildings& buildings) const;
    EventName nameOfUnit(const std::string& name) const;
    void tick(const MCEventThing& thing);
    /// <summary>Keeps what it names now in its lists, though it may be ticked no more.</summary>
    void see();

    /// <summary>The sides a building can go to, in the order they are listed.</summary>
    std::span<const int32_t> sidesOffered() const;
    /// <summary>
    /// The choice of <paramref name="id"/>, where a number says which it is too: what was chosen, or else what the number
    /// says, <paramref name="byNumber"/>. A number half typed says another, or none.
    /// </summary>
    int32_t chosenOr(EventSettingId id, int32_t byNumber) const;
    /// <summary>Keeps those choices as they are while a number is typed.</summary>
    void keepChoices();

    /// <summary>Which of its State's choices it is, and makes it one.</summary>
    int32_t state() const;
    void setState(int32_t choice);

    EditorMap& _map;
    const MCMissionSource& _mission;
    Where _where;
    /// <summary>Whether an action can be a train's speed: the mission has trains, or this one is that already.</summary>
    bool _offersTrains = false;
    EventPart _part;
    bool _isNot = false;
    std::map<EventSettingId, int32_t> _choices;
    /// <summary>The parts it was before, by their kinds' places.</summary>
    std::map<size_t, EventPart> _kept;
    std::vector<MCEventThing> _seenThings;
    std::vector<std::string> _seenUnits;
    /// <summary>What is typed for a clock while it isn't one.</summary>
    std::optional<std::string> _badClock;
    /// <summary>What is typed for a cell while it has only one of the two.</summary>
    std::optional<int32_t> _typedCol;
    std::optional<int32_t> _typedRow;
    /// <summary>What was wrong with the last pick on the map.</summary>
    std::string _pickMistake;
};
