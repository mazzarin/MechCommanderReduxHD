#pragma once

#include "EventsBoxEdit.h"
#include "window/BoxFields.h"
#include "window/FormBox.h"
#include "window/PickList.h"

// Port-only (Redux HD; the workspace's SPEC-mission-events.md): Mission > Events on the systems without MFC, over
// EventsBoxEdit as EventsDialog and EventPartDialog are Windows'.

/// <summary>
/// Mission > Events: the mission's events in the order they are looked at, and the one picked: its name, what sets it off,
/// what else must be so and what it does, a sentence a line. Its conditions and actions are changed in a box of their own.
/// </summary>
class EventsBox final : public FormBox
{
public:
    /// <summary>The events of <paramref name="map"/>; <paramref name="host"/> shows the box of a line.</summary>
    EventsBox(EditorMap& map, WindowBoxHost& host) : _map(map), _host(host), _box(map) {}

    const char* file() const override { return "events.rml"; }
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    /// <summary>Gives the map the events, one step to undo.</summary>
    void accept() override;
    /// <summary>Closes the box, having asked when there are changes.</summary>
    void cancel() override;
    void enter() override;
    void update() override;

    /// <summary>Whether the map has other events now.</summary>
    bool isMapChanged() const { return _isMapChanged; }

private:
    void fill() override;
    PickList& listOf(EventList list) { return _lines[static_cast<size_t>(list)]; }

    /// <summary>Lists the events and the lines of the one picked again: names, signs and sentences may have changed.</summary>
    void showLists();
    /// <summary>Picks in the lists what is picked in the box, alone.</summary>
    void showPicks();
    /// <summary>Lists them all, and shows the event picked: its name, and whether it can happen again.</summary>
    void showEvent();
    /// <summary>Enables what can be done with the event and the line picked, and says what's wrong.</summary>
    void showState();
    /// <summary>
    /// Enables the button <paramref name="id"/>, or not: one that has the keys hands them to <paramref name="next"/> first.
    /// </summary>
    void enableButton(const char* id, bool isEnabled, PickList& next);

    /// <summary>Does what the button <paramref name="name"/> is for.</summary>
    void press(std::string_view name, const std::string& value);
    /// <summary>Takes what is picked in the list of events, or in one of the event's, by the pointer or a key.</summary>
    void takeEventPick();
    void takeLinePick(EventList list);
    void deleteEvent();
    void removeLine();
    /// <summary>Opens the box of a line of the event's, or of a new one, and takes what it comes to.</summary>
    void openLine(EventList list, std::optional<size_t> line);

    EditorMap& _map;
    WindowBoxHost& _host;
    EventsBoxEdit _box;
    BoxFields _fields;
    PickList _events;
    std::array<PickList, std::size(EVENT_LISTS)> _lines;
    bool _isMapChanged = false;
};

/// <summary>
/// A condition or an action of an event: what kind it is, that kind's settings alone, and what it comes to in a sentence. A
/// setting can be picked on the map, for which the boxes step aside; one of "any of these" has a box like it, over it.
/// </summary>
class EventPartBox final : public FormBox
{
public:
    /// <summary>
    /// Changes <paramref name="edit"/>, a part of an event of <paramref name="map"/>. <paramref name="refresh"/> has the
    /// events read the map again after a pick, as it may have changed meanwhile.
    /// </summary>
    EventPartBox(EventPartEdit edit, CString title, EditorMap& map, WindowBoxHost& host, std::function<void()> refresh);

    const char* file() const override { return "event-part.rml"; }
    void act(const UiAct& act) override;
    bool key(SDL_Keycode key) override;
    /// <summary>Ends the box once nothing is wrong.</summary>
    void accept() override;
    void enter() override;
    void update() override;

    EventPart part() const { return _edit.part(); }

private:
    void fill() override;
    /// <summary>
    /// Makes the settings its kind has now, in the places Windows' box has them. The setting that has the keys keeps them,
    /// where it's still there; else the kinds have them.
    /// </summary>
    void place();
    /// <summary>Fills in the list of the setting <paramref name="index"/>.</summary>
    void fillList(size_t index);
    /// <summary>The setting whose field, list or button has the keys.</summary>
    std::optional<EventSettingId> focusedSetting() const;
    void focus(EventSettingId id);
    /// <summary>Whether a drop-down list <paramref name="width"/> units wide has room for each of <paramref name="choices"/>.</summary>
    bool hasRoom(const std::vector<std::string>& choices, int width) const;
    /// <summary>
    /// Says what the part comes to or what's wrong, and enables OK; the settings are placed anew when they aren't the ones
    /// shown any more.
    /// </summary>
    void showChange();
    void change(const BoxFieldChange& change);
    /// <summary>The number typed in the field <paramref name="id"/>.</summary>
    std::optional<int32_t> numberIn(const std::string& id) const;
    /// <summary>Opens the box of the salvage that the setting <paramref name="index"/> is, or takes it all away.</summary>
    void editSalvage(const BoxFieldChange& change, size_t index);
    /// <summary>Ticks the name <paramref name="name"/> of the list, or no more.</summary>
    void turnTick(size_t name);
    void pickOnMap(size_t index);

    /// <summary>Whether it has the list of the conditions of "any of these".</summary>
    bool hasAmong() const;
    /// <summary>The condition picked in it.</summary>
    std::optional<size_t> pickedAmong() const;
    /// <summary>Opens the box of a condition of it, or of a new one.</summary>
    void editAmong(std::optional<size_t> line);
    void removeAmong();
    /// <summary>Shows them again, with <paramref name="line"/> picked.</summary>
    void showAmong(std::optional<size_t> line);

    EventPartEdit _edit;
    CString _title;
    EditorMap& _map;
    WindowBoxHost& _host;
    std::function<void()> _refresh;
    BoxFields _fields;
    /// <summary>The settings as they were when their fields were made.</summary>
    std::vector<EventSetting> _settings;
    /// <summary>The list of the kind that has one: the names to tick, or the conditions of "any of these".</summary>
    std::optional<PickList> _list;
    size_t _listed = 0;
};
