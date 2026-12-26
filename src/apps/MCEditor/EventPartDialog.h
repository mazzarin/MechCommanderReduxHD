#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "EventPartEdit.h"
#include "FindingText.h"
#include "SearchList.h"

/// <summary>What the boxes of a condition or an action are changing, kept while they are away for a pick on the map.</summary>
struct EventPartDraft
{
    explicit EventPartDraft(EventPartEdit edit) : edit(std::move(edit)) {}

    /// <summary>The one of the box on top.</summary>
    EventPartDraft& top() { return among != nullptr ? among->top() : *this; }

    EventPartEdit edit;
    /// <summary>The setting whose value is being picked on the map.</summary>
    std::optional<EventSettingId> picking;
    /// <summary>One of "any of these", while its box is open over this one's; and its place, none for a new one.</summary>
    std::unique_ptr<EventPartDraft> among;
    std::optional<size_t> amongLine;
};

/// <summary>
/// Port-only (Redux HD; the workspace's SPEC-mission-events.md): the small box of the Events box: a condition or an action
/// of an event: what kind it is, that kind's settings alone, and what it comes to in a sentence. A box can't be up while
/// something is picked on the map: it closes with <see cref="PICKING"/>, and the Events box opens it again with its draft.
/// </summary>
class EventPartDialog : public CDialog
{
public:
    /// <summary>The dialog template.</summary>
    enum
    {
        IDD = IDD_EVENT_PART_DIALOG
    };

    /// <summary>What it closes with, besides OK and Cancel, for a value to be picked on the map.</summary>
    static constexpr int PICKING = IDC_EVENT_SETTINGS;

    /// <summary>The box of <paramref name="draft"/>, titled <paramref name="title"/>.</summary>
    EventPartDialog(EventPartDraft& draft, const CString& title, CWnd* pParent);

    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    void DoDataExchange(CDataExchange* pDX) override;
    BOOL OnInitDialog() override;
    /// <summary>Closes the box once nothing is wrong.</summary>
    void OnOK() override;

    afx_msg void OnKindPicked();
    afx_msg void OnNot();
    /// <summary>A field or a drop-down list of a setting has another value.</summary>
    afx_msg void OnSettingChanged(UINT nID);
    /// <summary>A button of a setting: Pick on Map, or those of a list of conditions.</summary>
    afx_msg void OnSettingButton(UINT nID);
    /// <summary>A line of a setting's list is ticked or picked.</summary>
    afx_msg void OnLineChanged(UINT nID, NMHDR* pNMHDR, LRESULT* pResult);
    afx_msg void OnLineDoubleClicked(UINT nID, NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>The Delete key removes the condition picked.</summary>
    afx_msg void OnLineKey(UINT nID, NMHDR* pNMHDR, LRESULT* pResult);
    /// <summary>Places the settings anew, asked by a message: the control that changed them may go too.</summary>
    afx_msg LRESULT OnPlaceSettings(WPARAM wParam, LPARAM lParam);
    /// <summary>
    /// Opens the box of the draft of one of "any of these" over this one's: asked by a message for the same reason, and
    /// after a pick on the map.
    /// </summary>
    afx_msg LRESULT OnOpenAmong(WPARAM wParam, LPARAM lParam);
    /// <summary>Removes the condition picked in "any of these", asked by a message too.</summary>
    afx_msg LRESULT OnRemoveAmong(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>A setting's place, in dialog units from the settings' top left corner.</summary>
    struct Place
    {
        int left = 0;
        int top = 0;
        /// <summary>Its caption's width, and its field's.</summary>
        int captionWidth = 0;
        int width = 0;
        /// <summary>Where its button is; none for no button.</summary>
        std::optional<int> button;
    };

    /// <summary>The places of the settings, and how high they are together.</summary>
    std::pair<std::vector<Place>, int> places();
    /// <summary>How many columns a drop-down list of <paramref name="choices"/> takes.</summary>
    int columnsOf(const std::vector<std::string>& choices);
    /// <summary>Makes the controls of the settings the kind has now, and the box as high as they need.</summary>
    void placeSettings();
    void placeSetting(size_t index, const Place& place);
    void placeNames(size_t index, const Place& place);
    void placeAmong(size_t index, const Place& place);
    /// <summary>
    /// Makes a control of the window class <paramref name="windowClass"/> at <paramref name="place"/>, in dialog units from
    /// the settings' top left corner.
    /// </summary>
    CWnd& addControl(std::unique_ptr<CWnd> control, LPCTSTR windowClass, const CString& text, DWORD style,
                     DWORD exStyle, const CRect& place, UINT id);
    CWnd& addButton(const CString& text, int left, int top, UINT id);
    CWnd& addField(const CString& text, int left, int top, int width, DWORD style, UINT most, UINT id);
    SearchList& addList(size_t index, const Place& place);
    /// <summary>Moves what's under the settings, and the box's foot, for settings <paramref name="height"/> units high.</summary>
    void fitTo(int height);
    /// <summary>
    /// Says what the part comes to or what's wrong, and enables OK; the settings are placed anew when they aren't the ones
    /// shown any more.
    /// </summary>
    void showChange();
    /// <summary>What the edit has of a setting besides its value: what its controls are made for.</summary>
    static std::vector<EventSetting> shapesOf(std::vector<EventSetting> settings);
    /// <summary>The list of the conditions of "any of these"; null while the kind isn't that.</summary>
    SearchList* amongList();
    /// <summary>Enables what can be done with the condition picked in it.</summary>
    void enableAmong();
    /// <summary>Has the box of a condition of it opened; of a new one without <paramref name="line"/>.</summary>
    void editAmong(std::optional<size_t> line);
    void showNumber(const EventSetting& setting, UINT id);

    EventPartDraft& _draft;
    CString _title;
    CComboBox _kinds;
    FindingText _finding;
    CImageList _checkBoxes;
    /// <summary>The settings its controls were made for, and the controls.</summary>
    std::vector<EventSetting> _settings;
    std::vector<std::unique_ptr<CWnd>> _controls;
    /// <summary>Whether the program is changing the controls.</summary>
    bool _isPlacing = false;
};
