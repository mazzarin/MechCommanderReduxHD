#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

#include "FindingText.h"
#include "MissionEventsEdit.h"
#include "SearchList.h"

class EditorMap;
struct EventPartDraft;

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-mission-events.md): Mission > Events: the mission's events in the order they
/// are looked at, and the one picked: its name, what sets it off, what else must be so and what it does, a sentence a line.
/// Its conditions and actions are changed in a box of their own (<see cref="EventPartDialog"/>). The view shows it modeless,
/// as it goes away while a place is picked on the map; while it is shown the editor's window waits, as for a modal box.
/// </summary>
class EventsDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_EVENTS_DIALOG
    };

    EventsDialog(EditorMap& map, CWnd* pParent);
    ~EventsDialog() override;

    /// <summary>Whether OK or Cancel closed it; else it is shown, or away for a pick on the map.</summary>
    bool isClosed() const { return _isClosed; }
    /// <summary>Shows it again as it was, with the box it was changing a condition or an action in.</summary>
    void comeBack();

    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    /// <summary>Gives the map the events, one step to undo, and closes the box.</summary>
    void OnOK() override;
    /// <summary>Closes the box, having asked when there are changes.</summary>
    void OnCancel() override;

    afx_msg void OnDestroy();
    afx_msg void OnEventPicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>A click under the events leaves the one shown picked.</summary>
    afx_msg void OnEventsClicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>A double-click on an event is for its name.</summary>
    afx_msg void OnEventDoubleClicked(NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>The Delete key deletes the event.</summary>
    afx_msg void OnEventKey(NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnAdd();
    afx_msg void OnCopy();
    afx_msg void OnDelete();
    afx_msg void OnUp();
    afx_msg void OnDown();
    afx_msg void OnNameChanged();
    /// <summary>A name the event can't have gives way to the one it has as the keys leave the field.</summary>
    afx_msg void OnNameLeft();
    afx_msg void OnAgain();

    afx_msg void OnLinePicked(UINT nID, NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLineDoubleClicked(UINT nID, NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>The Delete key removes the line.</summary>
    afx_msg void OnLineKey(UINT nID, NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>The Add button of one of the lists.</summary>
    afx_msg void OnAddLine(UINT nID);
    afx_msg void OnEditLine();
    afx_msg void OnRemoveLine();
    afx_msg void OnLineUp();
    afx_msg void OnLineDown();

    /// <summary>What was picked on the map (<see cref="WM_EDITOR_PICKED"/>).</summary>
    afx_msg LRESULT OnPicked(WPARAM wParam, LPARAM lParam);

    /// <summary>Another tool took the pick's place (<see cref="WM_EDITOR_PICK_LEFT"/>): the box comes back.</summary>
    afx_msg LRESULT OnPickLeft(WPARAM wParam, LPARAM lParam);
    /// <summary>Opens the box of the draft, asked by a message: a pick's tool is done by then.</summary>
    afx_msg LRESULT OnOpenDraft(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>A list of the event's, by its place: When, Only if, Do.</summary>
    static constexpr size_t LISTS = 3;

    SearchList& listOf(EventList list) { return _lines[static_cast<size_t>(list)]; }
    /// <summary>The line picked, in whichever list.</summary>
    std::optional<EventLine> pickedLine() const;
    /// <summary>Picks a line, and no other of any list.</summary>
    void pickLine(const std::optional<EventLine>& at);

    /// <summary>Lists the events and shows the one picked, <paramref name="event"/>.</summary>
    void showEvents(std::optional<size_t> event);
    /// <summary>Lists the events and the lines of the one picked again: names, signs and sentences may have changed.</summary>
    void showLines();
    /// <summary>Shows the event picked: its name, whether it can happen again, and its lines.</summary>
    void showEvent();
    /// <summary>Enables what can be done with the event and the line picked, and says what's wrong.</summary>
    void showState();
    void showFinding();
    /// <summary>The sign of a line of a list that has <paramref name="findings"/>.</summary>
    static int iconOf(const std::vector<EventFinding>& findings);

    /// <summary>
    /// Gives the event the name typed, once it's whole: letter by letter it would take over whatever waits for an event of
    /// one of the names on the way.
    /// </summary>
    void takeName();
    /// <summary>
    /// The name in the field, in UTF-8, once it isn't the one shown there: the field can't show every letter that a
    /// mission's text can have in a name, so the event's own stays while no one changes it.
    /// </summary>
    std::optional<std::string> typedName() const;
    void moveEvent(int32_t step);
    void moveLine(int32_t step);
    /// <summary>Opens the box of a line of the event's, or of a new one.</summary>
    void openLine(EventList list, std::optional<size_t> line);
    void openDraft();
    /// <summary>Goes away for the value the draft asks to be picked on the map.</summary>
    void pickOnMap();
    /// <summary>Has the editor's window wait while the box is shown, or not.</summary>
    void holdEditor(bool isHeld);
    void close();

    EditorMap& _map;
    EventsEdit _edit;
    /// <summary>The event shown.</summary>
    std::optional<size_t> _event;
    /// <summary>What's wrong with the name typed, which the event hasn't then.</summary>
    std::string _nameMistake;
    /// <summary>What the name's field was given to show.</summary>
    CString _shownName;

    /// <summary>What the box of a condition or an action is changing, and where it goes.</summary>
    std::unique_ptr<EventPartDraft> _draft;
    EventLine _draftPlace;
    bool _isDraftNew = false;

    CImageList _signs;
    SearchList _events;
    std::array<SearchList, LISTS> _lines;
    CEdit _name;
    FindingText _finding;
    /// <summary>Whether the program is changing the controls.</summary>
    bool _isShowing = false;
    bool _isClosed = false;
};
