#include "stdafx.h"
#include "EventPartDialog.h"

#include "DialogLayout.h"
#include "DialogTheme.h"
#include "EditorIcons.h"
#include "EditorText.h"
#include "EditorTheme.h"
#include "MissionForceEdit.h"
#include "resource.h"

#include <algorithm>
#include <utility>

namespace
{
    using namespace DialogLayout;

    constexpr UINT WM_PLACE_SETTINGS = WM_APP + 1;
    constexpr UINT WM_OPEN_AMONG = WM_APP + 2;
    constexpr UINT WM_REMOVE_AMONG = WM_APP + 3;

    /// <summary>The settings' columns, as the unit orders' are.</summary>
    constexpr int COLUMNS = 4;
    constexpr int COLUMN_WIDTH = 88;
    constexpr int COLUMN_STEP = COLUMN_WIDTH + APART_GAP;
    /// <summary>The columns of a list, a text or a long name: its button is in the last.</summary>
    constexpr int WIDE_COLUMNS = COLUMNS - 1;
    constexpr int LIST_HEIGHT = 60;
    /// <summary>A cell's column or row: half a column of the box.</summary>
    constexpr int CELL_WIDTH = (COLUMN_WIDTH - APART_GAP) / 2;
    constexpr int ROW_HEIGHT = TEXT_HEIGHT + CLOSE_GAP + FIELD_HEIGHT;
    /// <summary>The box's margin, and what's between the settings, what they come to, and its buttons.</summary>
    constexpr int MARGIN = 12;
    /// <summary>Where the settings start, under the kind: IDC_EVENT_SETTINGS in the template.</summary>
    constexpr int SETTINGS_TOP = 50;
    constexpr int FINDING_HEIGHT = 2 * TEXT_HEIGHT;

    /// <summary>What is beside the text in a drop-down list, in pixels at the standard scale.</summary>
    constexpr int DROP_DOWN_SIDES = 32;
    /// <summary>Room for the list a drop-down opens, which the theme makes as high as it needs.</summary>
    constexpr int DROP_DOWN_HEIGHT = 100;

    /// <summary>The most characters of a number, a cell's column and a time ("99:59").</summary>
    constexpr UINT NUMBER_CHARS = 5;
    constexpr UINT CELL_CHARS = 3;
    constexpr UINT CLOCK_CHARS = 5;

    // A setting's controls have ids of their own: its first one, and the part of it.
    constexpr UINT SETTING_IDS = 8;
    constexpr UINT FIELD_PART = 0;
    constexpr UINT ROW_PART = 1;
    constexpr UINT PICK_PART = 2;
    constexpr UINT ADD_PART = 3;
    constexpr UINT EDIT_PART = 4;
    constexpr UINT REMOVE_PART = 5;
    constexpr UINT NO_ID = static_cast<UINT>(IDC_STATIC);

    constexpr DWORD CONTROL_STYLE = WS_CHILD | WS_VISIBLE;
    // The check boxes are this box's: a list that didn't share them would take them with it when the settings change.
    constexpr DWORD LIST_STYLE = CONTROL_STYLE | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_NOCOLUMNHEADER |
                                 LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_ALIGNLEFT | LVS_SHAREIMAGELISTS;
    constexpr SearchList::Column NAME_COLUMNS[] = {
        {.title = 0, .share = 5}, {.title = 0, .share = 4}, {.title = 0, .share = 2}};
    constexpr SearchList::Column AMONG_COLUMNS[] = {{.title = 0, .share = 1}};

    constexpr UINT idOf(size_t setting, UINT part)
    {
        return IDC_EVENT_SETTING_FIRST + static_cast<UINT>(setting) * SETTING_IDS + part;
    }

    constexpr size_t settingOf(UINT id)
    {
        return (id - IDC_EVENT_SETTING_FIRST) / SETTING_IDS;
    }

    constexpr UINT partOf(UINT id)
    {
        return (id - IDC_EVENT_SETTING_FIRST) % SETTING_IDS;
    }

    bool isList(const EventSetting& setting)
    {
        return setting.kind == EventSettingKind::Names || setting.kind == EventSettingKind::Parts;
    }

    constexpr int columnLeft(int column)
    {
        return column * COLUMN_STEP;
    }

    constexpr int widthOf(int columns)
    {
        return columns * COLUMN_STEP - APART_GAP;
    }
}

EventPartDialog::EventPartDialog(EventPartDraft& draft, const CString& title, CWnd* pParent)
    : CDialog(IDD, pParent), _draft(draft), _title(title)
{
    makeCheckBoxes(_checkBoxes);
}

BEGIN_MESSAGE_MAP(EventPartDialog, CDialog)
ON_CBN_SELCHANGE(IDC_EVENT_KIND, &EventPartDialog::OnKindPicked)
ON_BN_CLICKED(IDC_EVENT_NOT, &EventPartDialog::OnNot)
ON_CONTROL_RANGE(CBN_SELCHANGE, IDC_EVENT_SETTING_FIRST, IDC_EVENT_SETTING_LAST, &EventPartDialog::OnSettingChanged)
ON_CONTROL_RANGE(EN_CHANGE, IDC_EVENT_SETTING_FIRST, IDC_EVENT_SETTING_LAST, &EventPartDialog::OnSettingChanged)
ON_CONTROL_RANGE(BN_CLICKED, IDC_EVENT_SETTING_FIRST, IDC_EVENT_SETTING_LAST, &EventPartDialog::OnSettingButton)
ON_NOTIFY_RANGE(LVN_ITEMCHANGED, IDC_EVENT_SETTING_FIRST, IDC_EVENT_SETTING_LAST, &EventPartDialog::OnLineChanged)
ON_NOTIFY_RANGE(NM_DBLCLK, IDC_EVENT_SETTING_FIRST, IDC_EVENT_SETTING_LAST, &EventPartDialog::OnLineDoubleClicked)
ON_NOTIFY_RANGE(LVN_KEYDOWN, IDC_EVENT_SETTING_FIRST, IDC_EVENT_SETTING_LAST, &EventPartDialog::OnLineKey)
ON_MESSAGE(WM_PLACE_SETTINGS, &EventPartDialog::OnPlaceSettings)
ON_MESSAGE(WM_OPEN_AMONG, &EventPartDialog::OnOpenAmong)
ON_MESSAGE(WM_REMOVE_AMONG, &EventPartDialog::OnRemoveAmong)
END_MESSAGE_MAP()

void EventPartDialog::DoDataExchange(CDataExchange* pDX)
{
    DDX_Control(pDX, IDC_EVENT_KIND, _kinds);
    DDX_Control(pDX, IDC_EVENT_FINDING, _finding);
}

BOOL EventPartDialog::OnInitDialog()
{
    CDialog::OnInitDialog();
    SetWindowText(_title);
    const EventPartEdit& edit = _draft.edit;

    for (const std::string_view kind : edit.kinds())
    {
        _kinds.AddString(shownText(std::string(kind)));
    }

    _kinds.SetCurSel(static_cast<int>(edit.kind()));
    SetDlgItemText(IDC_EVENT_KIND_LABEL, resourceText(edit.list() == EventList::When     ? IDS_EVENT_WHEN_KIND
                                                      : edit.list() == EventList::OnlyIf ? IDS_EVENT_ONLY_IF_KIND
                                                                                         : IDS_EVENT_DO_KIND));
    CheckDlgButton(IDC_EVENT_NOT, edit.isNot() ? BST_CHECKED : BST_UNCHECKED);
    GetDlgItem(IDC_EVENT_NOT)->ShowWindow(edit.canBeNot() ? SW_SHOW : SW_HIDE);
    placeSettings();

    if (_draft.among != nullptr)
    {
        PostMessage(WM_OPEN_AMONG);
    }

    return TRUE;
}

BOOL EventPartDialog::PreTranslateMessage(MSG* pMsg)
{
    // Enter edits the condition picked, as a double-click does, rather than closing the box.
    if (SearchList* const list = amongList(); list != nullptr && list->isEnter(*pMsg))
    {
        editAmong(list->picked());
        return TRUE;
    }

    return CDialog::PreTranslateMessage(pMsg);
}

void EventPartDialog::OnOK()
{
    if (_draft.edit.mistake().empty())
    {
        CDialog::OnOK();
    }
}

int EventPartDialog::columnsOf(const std::vector<std::string>& choices)
{
    CClientDC dc(this);
    CFont* before = dc.SelectObject(GetFont());
    int widest = 0;

    for (const std::string& choice : choices)
    {
        widest = (std::max)(widest, static_cast<int>(dc.GetTextExtent(shownText(choice)).cx));
    }

    dc.SelectObject(before);
    const int needed = widest + EditorTheme::get().scaled(DROP_DOWN_SIDES);
    int columns = 1;

    while (columns < WIDE_COLUMNS && across(*this, widthOf(columns)) < needed)
    {
        columns++;
    }

    return columns;
}

std::pair<std::vector<EventPartDialog::Place>, int> EventPartDialog::places()
{
    std::vector<Place> places(_settings.size());
    int top = 0;
    int column = 0;
    std::optional<size_t> last;
    // A caption has the room up to the next one's.
    const auto endRow = [&]
    {
        if (last.has_value())
        {
            places[*last].captionWidth = widthOf(COLUMNS) - places[*last].left;
            top += ROW_HEIGHT + APART_GAP;
        }

        column = 0;
        last.reset();
    };

    const auto put = [&](size_t index, int columns, int field)
    {
        const int left = columnLeft(column);

        if (last.has_value())
        {
            places[*last].captionWidth = left - APART_GAP - places[*last].left;
        }

        places[index] = {.left = left, .top = top, .captionWidth = 0, .width = field, .button = std::nullopt};
        column += columns;
        last = index;
    };

    for (size_t i = 0; i < _settings.size(); i++)
    {
        const EventSetting& setting = _settings[i];
        const bool isAlone = _settings.size() == 1;

        if (isList(setting))
        {
            continue;
        }

        switch (setting.id)
        {
            case EventSettingId::Place:
            {
                // Its cell, where it has one, comes between it and the button.
                const bool hasCell = i + 1 < _settings.size() && _settings[i + 1].id == EventSettingId::PlaceCell;
                const int columns = hasCell ? WIDE_COLUMNS - 1 : WIDE_COLUMNS;
                endRow();
                put(i, columns, widthOf(columns));

                if (hasCell)
                {
                    i++;
                    put(i, 1, CELL_WIDTH);
                }

                places[hasCell ? i - 1 : i].button = columnLeft(WIDE_COLUMNS);
                endRow();
                break;
            }
            case EventSettingId::MarkerCell:
            {
                endRow();
                put(i, 1, CELL_WIDTH);
                places[i].button = columnLeft(1);
                endRow();
                break;
            }
            case EventSettingId::Line:
            {
                const int columns = isAlone ? COLUMNS : WIDE_COLUMNS;
                put(i, columns, widthOf(columns));
                break;
            }
            default:
            {
                const bool isLong = setting.id == EventSettingId::Objective || setting.id == EventSettingId::Event;
                const int columns = isLong                                     ? WIDE_COLUMNS
                                    : setting.kind == EventSettingKind::Choice ? columnsOf(setting.choices)
                                                                               : 1;
                // How many of them there are stays beside its number.
                const int needed = setting.id == EventSettingId::HowMany ? columns + 1 : columns;

                if (column + needed > COLUMNS)
                {
                    endRow();
                }

                put(i, columns, widthOf(columns));
                break;
            }
        }
    }

    endRow();

    // The lists come last, however many short settings there are.
    for (size_t i = 0; i < _settings.size(); i++)
    {
        if (isList(_settings[i]))
        {
            places[i] = {.left = 0,
                         .top = top,
                         .captionWidth = widthOf(WIDE_COLUMNS),
                         .width = widthOf(WIDE_COLUMNS),
                         .button = columnLeft(WIDE_COLUMNS)};
            top += TEXT_HEIGHT + CLOSE_GAP + LIST_HEIGHT + APART_GAP;
        }
    }

    return {std::move(places), (std::max)(top - APART_GAP, 0)};
}

CWnd& EventPartDialog::addControl(std::unique_ptr<CWnd> control, LPCTSTR windowClass, const CString& text, DWORD style,
                                  DWORD exStyle, const CRect& place, UINT id)
{
    // Rounded to pixels as the system does a template's controls, to line up with them.
    const CPoint corner(across(*this, MARGIN + place.left), down(*this, SETTINGS_TOP + place.top));
    const CSize size(across(*this, place.Width()), down(*this, place.Height()));
    control->CreateEx(exStyle, windowClass, text, CONTROL_STYLE | style, CRect(corner, size), this, id);
    control->SetFont(GetFont());
    // Before the box's own foot for Tab, in the order they are made.
    const CWnd* const before = _controls.empty() ? GetDlgItem(IDC_EVENT_SETTINGS) : _controls.back().get();
    control->SetWindowPos(before, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    _controls.push_back(std::move(control));
    return *_controls.back();
}

CWnd& EventPartDialog::addButton(const CString& text, int left, int top, UINT id)
{
    return addControl(std::make_unique<CButton>(), "BUTTON", text, WS_TABSTOP | BS_PUSHBUTTON, 0,
                      CRect(CPoint(left, top), CSize(COLUMN_WIDTH, FIELD_HEIGHT)), id);
}

CWnd& EventPartDialog::addField(const CString& text, int left, int top, int width, DWORD style, UINT most, UINT id)
{
    auto& field =
        static_cast<CEdit&>(addControl(std::make_unique<CEdit>(), "EDIT", text, WS_TABSTOP | ES_AUTOHSCROLL | style,
                                       WS_EX_CLIENTEDGE, CRect(CPoint(left, top), CSize(width, FIELD_HEIGHT)), id));
    field.SetLimitText(most);
    return field;
}

SearchList& EventPartDialog::addList(size_t index, const Place& place)
{
    const CRect units(CPoint(place.left, place.top + TEXT_HEIGHT + CLOSE_GAP), CSize(place.width, LIST_HEIGHT));
    return static_cast<SearchList&>(addControl(std::make_unique<SearchList>(), WC_LISTVIEW, CString(), LIST_STYLE, 0,
                                               units, idOf(index, FIELD_PART)));
}

void EventPartDialog::placeNames(size_t index, const Place& place)
{
    const EventSetting& setting = _settings[index];
    SearchList& list = addList(index, place);
    list.start(NAME_COLUMNS);
    list.SetExtendedStyle(list.GetExtendedStyle() | LVS_EX_CHECKBOXES);

    if (CImageList* const own = list.SetImageList(&_checkBoxes, LVSIL_STATE); own != nullptr)
    {
        own->DeleteImageList();
    }

    list.setEmptyText(shownText(setting.nothing));
    std::vector<SearchList::Line> lines;

    for (const EventName& name : setting.names)
    {
        lines.push_back({.key = lines.size(),
                         .texts = {shownText(name.name), shownText(name.type), shownText(name.side)},
                         .kind = {}});
    }

    list.setLines(std::move(lines));

    for (size_t name = 0; name < setting.names.size(); name++)
    {
        list.SetCheck(static_cast<int>(name), setting.names[name].isTicked ? TRUE : FALSE);
    }

    addButton(resourceText(IDS_PICK_ON_MAP), *place.button, place.top + TEXT_HEIGHT + CLOSE_GAP,
              idOf(index, PICK_PART));
}

void EventPartDialog::placeAmong(size_t index, const Place& place)
{
    SearchList& list = addList(index, place);
    list.start(AMONG_COLUMNS);
    std::vector<SearchList::Line> lines;

    for (const std::string& sentence : _draft.edit.among())
    {
        lines.push_back({.key = lines.size(), .texts = {shownText(sentence)}, .kind = {}});
    }

    list.setLines(std::move(lines));
    int top = place.top + TEXT_HEIGHT + CLOSE_GAP;

    for (const auto& [part, text] : {std::pair(ADD_PART, IDS_LIST_ADD), std::pair(EDIT_PART, IDS_LIST_EDIT),
                                     std::pair(REMOVE_PART, IDS_LIST_REMOVE)})
    {
        addButton(resourceText(text), *place.button, top, idOf(index, part));
        top += FIELD_HEIGHT + CLOSE_GAP;
    }

    enableAmong();
}

void EventPartDialog::showNumber(const EventSetting& setting, UINT id)
{
    // One out of its range is shown too, but not what stands for none.
    if (setting.value.value_or(-1) >= 0)
    {
        SetDlgItemInt(static_cast<int>(id), static_cast<UINT>(*setting.value), FALSE);
    }
}

void EventPartDialog::placeSetting(size_t index, const Place& place)
{
    const EventSetting& setting = _settings[index];
    const int field = place.top + TEXT_HEIGHT + CLOSE_GAP;
    const UINT id = idOf(index, FIELD_PART);
    addControl(std::make_unique<CStatic>(), "STATIC", shownText(setting.caption), SS_LEFT | SS_NOPREFIX | WS_GROUP, 0,
               CRect(CPoint(place.left, place.top), CSize(place.captionWidth, TEXT_HEIGHT)), NO_ID);

    switch (setting.kind)
    {
        case EventSettingKind::Choice:
        {
            auto& list = static_cast<CComboBox&>(
                addControl(std::make_unique<CComboBox>(), "COMBOBOX", CString(), WS_TABSTOP | DROP_DOWN_STYLE, 0,
                           CRect(CPoint(place.left, field), CSize(place.width, DROP_DOWN_HEIGHT)), id));

            for (const std::string& choice : setting.choices)
            {
                list.AddString(shownText(choice));
            }

            list.SetCurSel(setting.value.value_or(-1));
            break;
        }
        case EventSettingKind::Number:
        {
            addField(CString(), place.left, field, place.width, ES_NUMBER, NUMBER_CHARS, id);
            showNumber(setting, id);
            break;
        }
        case EventSettingKind::Clock:
            addField(shownText(setting.text), place.left, field, place.width, 0, CLOCK_CHARS, id);
            break;
        case EventSettingKind::Text:
            addField(shownText(setting.text), place.left, field, place.width, 0, static_cast<UINT>(setting.most), id);
            break;
        case EventSettingKind::Cell:
        {
            addField(CString(), place.left, field, place.width, ES_NUMBER, CELL_CHARS, id);
            addField(CString(), place.left + place.width + APART_GAP, field, place.width, ES_NUMBER, CELL_CHARS,
                     idOf(index, ROW_PART));

            if (setting.cell.has_value())
            {
                SetDlgItemInt(static_cast<int>(id), static_cast<UINT>(setting.cell->Col), FALSE);
                SetDlgItemInt(static_cast<int>(idOf(index, ROW_PART)), static_cast<UINT>(setting.cell->Row), FALSE);
            }

            break;
        }
        case EventSettingKind::Names:
        {
            placeNames(index, place);
            return;
        }
        case EventSettingKind::Parts:
        {
            placeAmong(index, place);
            return;
        }
    }

    if (place.button.has_value())
    {
        addButton(resourceText(IDS_PICK_ON_MAP), *place.button, field, idOf(index, PICK_PART));
    }
}

void EventPartDialog::placeSettings()
{
    // The setting that has the keys keeps them, where it's still there.
    const CWnd* const focused = GetFocus();
    const UINT focusedId = focused != nullptr && focused->GetParent() == this ? focused->GetDlgCtrlID() : 0;
    std::optional<EventSettingId> kept;

    if (focusedId >= IDC_EVENT_SETTING_FIRST && focusedId <= IDC_EVENT_SETTING_LAST)
    {
        kept = _settings[settingOf(focusedId)].id;
    }

    // A box that isn't shown yet would be by its drawing going on again.
    const bool isShown = IsWindowVisible() != FALSE;

    if (isShown)
    {
        SetRedraw(FALSE);
    }

    _isPlacing = true;
    _controls.clear();
    _settings = _draft.edit.settings();
    const auto [placed, height] = places();

    // Tab goes from the top down: the lists are the last.
    for (const bool lists : {false, true})
    {
        for (size_t i = 0; i < _settings.size(); i++)
        {
            if (isList(_settings[i]) == lists)
            {
                placeSetting(i, placed[i]);
            }
        }
    }

    fitTo(height);
    _isPlacing = false;

    if (isShown)
    {
        SetRedraw(TRUE);
        RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }

    if (kept.has_value())
    {
        const auto same = std::ranges::find(_settings, *kept, &EventSetting::id);
        CWnd* const next =
            same != _settings.end()
                ? GetDlgItem(static_cast<int>(idOf(static_cast<size_t>(same - _settings.begin()), FIELD_PART)))
                : static_cast<CWnd*>(&_kinds);
        next->SetFocus();
    }

    showChange();
}

void EventPartDialog::fitTo(int height)
{
    // A kind with nothing to set leaves no gap for it.
    const int finding = SETTINGS_TOP + (height > 0 ? height + MARGIN : 0);
    const int foot = finding + FINDING_HEIGHT + MARGIN;
    const auto moveTo = [this](CWnd& control, int top)
    {
        CRect place;
        control.GetWindowRect(&place);
        ScreenToClient(&place);
        control.SetWindowPos(nullptr, place.left, down(*this, top), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    };

    moveTo(_finding, finding);
    moveTo(*GetDlgItem(IDOK), foot);
    moveTo(*GetDlgItem(IDCANCEL), foot);
    CRect window;
    GetWindowRect(&window);
    CRect client;
    GetClientRect(&client);
    window.bottom += down(*this, foot + FIELD_HEIGHT + MARGIN) - client.Height();
    // One that grew past the screen's foot goes up.
    MONITORINFO screen = {sizeof(screen)};

    if (GetMonitorInfo(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &screen) != FALSE)
    {
        const int past = (std::max)(static_cast<int>(window.bottom - screen.rcWork.bottom), 0);
        window.OffsetRect(0, -(std::min)(past, static_cast<int>((std::max)(window.top - screen.rcWork.top, 0L))));
    }

    MoveWindow(window);
}

std::vector<EventSetting> EventPartDialog::shapesOf(std::vector<EventSetting> settings)
{
    for (EventSetting& setting : settings)
    {
        setting.value.reset();
        setting.least = 0;
        setting.most = 0;
        setting.text.clear();
        setting.cell.reset();
        std::ranges::for_each(setting.names, [](EventName& name) { name.isTicked = false; });
    }

    return settings;
}

void EventPartDialog::showChange()
{
    const EventPartEdit& edit = _draft.edit;

    if (shapesOf(edit.settings()) != shapesOf(_settings))
    {
        PostMessage(WM_PLACE_SETTINGS);
        return;
    }

    const std::string mistake = edit.mistake();
    const SearchList* const among = amongList();
    const std::optional<size_t> line = among != nullptr ? among->picked() : std::nullopt;

    if (!mistake.empty())
    {
        _finding.show(shownText(mistake), FindingText::Tone::Mistake);
    }
    else if (line.has_value() && !edit.canEditAmong(*line))
    {
        _finding.show(resourceText(IDS_EVENT_IN_TEXT), FindingText::Tone::Plain);
    }
    else
    {
        _finding.show(shownText(sentenceOf(edit.sentence())), FindingText::Tone::Plain);
    }

    enableButton(*this, IDOK, mistake.empty(), _kinds);
}

LRESULT EventPartDialog::OnPlaceSettings([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    placeSettings();
    return 0;
}

void EventPartDialog::OnKindPicked()
{
    _draft.edit.setKind(static_cast<size_t>(_kinds.GetCurSel()));
    placeSettings();
}

void EventPartDialog::OnNot()
{
    _draft.edit.setNot(IsDlgButtonChecked(IDC_EVENT_NOT) == BST_CHECKED);
    showChange();
}

void EventPartDialog::OnSettingChanged(UINT nID)
{
    if (_isPlacing)
    {
        return;
    }

    const size_t index = settingOf(nID);
    const EventSetting& setting = _settings[index];
    EventPartEdit& edit = _draft.edit;
    const auto number = [this](UINT id)
    {
        BOOL isNumber = FALSE;
        const UINT typed = GetDlgItemInt(static_cast<int>(id), &isNumber, FALSE);
        return isNumber != FALSE ? std::optional(static_cast<int32_t>(typed)) : std::nullopt;
    };

    switch (setting.kind)
    {
        case EventSettingKind::Choice:
        {
            const int chosen = static_cast<CComboBox*>(GetDlgItem(static_cast<int>(nID)))->GetCurSel();
            edit.setValue(setting.id, chosen != CB_ERR ? std::optional(chosen) : std::nullopt);
            break;
        }
        case EventSettingKind::Number:
            edit.setValue(setting.id, number(nID));
            break;
        case EventSettingKind::Clock:
        case EventSettingKind::Text:
            edit.setText(setting.id, typedText(*this, static_cast<int>(nID)));
            break;
        case EventSettingKind::Cell:
        {
            const std::optional<int32_t> col = number(idOf(index, FIELD_PART));
            const std::optional<int32_t> row = number(idOf(index, ROW_PART));
            edit.setCell(setting.id, col.has_value() && row.has_value()
                                         ? std::optional(MCMapCell{.Col = *col, .Row = *row})
                                         : std::nullopt);
            break;
        }
        default:
            break;
    }

    showChange();
}

void EventPartDialog::OnSettingButton(UINT nID)
{
    switch (partOf(nID))
    {
        case PICK_PART:
        {
            _draft.picking = _settings[settingOf(nID)].id;
            EndDialog(PICKING);
            break;
        }
        case ADD_PART:
            editAmong(std::nullopt);
            break;
        case EDIT_PART:
            editAmong(amongList()->picked());
            break;
        case REMOVE_PART:
            PostMessage(WM_REMOVE_AMONG);
            break;
        default:
            break;
    }
}

void EventPartDialog::OnLineChanged(UINT nID, NMHDR* pNMHDR, LRESULT* pResult)
{
    *pResult = 0;

    if (_isPlacing)
    {
        return;
    }

    const EventSetting& setting = _settings[settingOf(nID)];
    const auto& change = *reinterpret_cast<const NMLISTVIEW*>(pNMHDR);

    if (setting.kind == EventSettingKind::Parts)
    {
        if (SearchList::isPickChanged(pNMHDR))
        {
            enableAmong();
            showChange();
        }
    }
    else if (((change.uNewState ^ change.uOldState) & LVIS_STATEIMAGEMASK) != 0)
    {
        const auto& list = static_cast<const SearchList&>(*GetDlgItem(static_cast<int>(nID)));
        _draft.edit.setTicked(setting.id, static_cast<size_t>(change.iItem), list.GetCheck(change.iItem) != FALSE);
        showChange();
    }
}

void EventPartDialog::OnLineDoubleClicked(UINT nID, [[maybe_unused]] NMHDR* pNMHDR, LRESULT* pResult)
{
    if (_settings[settingOf(nID)].kind == EventSettingKind::Parts)
    {
        editAmong(amongList()->picked());
    }

    *pResult = 0;
}

void EventPartDialog::OnLineKey(UINT nID, NMHDR* pNMHDR, LRESULT* pResult)
{
    if (_settings[settingOf(nID)].kind == EventSettingKind::Parts &&
        reinterpret_cast<const NMLVKEYDOWN*>(pNMHDR)->wVKey == VK_DELETE)
    {
        PostMessage(WM_REMOVE_AMONG);
    }

    *pResult = 0;
}

SearchList* EventPartDialog::amongList()
{
    const auto parts = std::ranges::find(_settings, EventSettingKind::Parts, &EventSetting::kind);
    return parts != _settings.end()
               ? static_cast<SearchList*>(
                     GetDlgItem(static_cast<int>(idOf(static_cast<size_t>(parts - _settings.begin()), FIELD_PART))))
               : nullptr;
}

void EventPartDialog::enableAmong()
{
    SearchList& list = *amongList();
    const EventPartEdit& edit = _draft.edit;
    const std::optional<size_t> line = list.picked();
    const auto first = static_cast<UINT>(list.GetDlgCtrlID());
    enableButton(*this, static_cast<int>(first + ADD_PART), edit.canAddAmong(), list);
    enableButton(*this, static_cast<int>(first + EDIT_PART), line.has_value() && edit.canEditAmong(*line), list);
    enableButton(*this, static_cast<int>(first + REMOVE_PART), line.has_value(), list);
}

void EventPartDialog::editAmong(std::optional<size_t> line)
{
    const EventPartEdit& edit = _draft.edit;

    if (line.has_value() ? !edit.canEditAmong(*line) : !edit.canAddAmong())
    {
        return;
    }

    _draft.among = std::make_unique<EventPartDraft>(edit.editAmong(line));
    _draft.amongLine = line;
    PostMessage(WM_OPEN_AMONG);
}

LRESULT EventPartDialog::OnRemoveAmong([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    if (const std::optional<size_t> line = amongList()->picked(); line.has_value())
    {
        _draft.edit.removeAmong(*line);
        placeSettings();

        // The one after it takes its place, picked.
        if (const size_t left = _draft.edit.among().size(); left > 0)
        {
            amongList()->pick((std::min)(*line, left - 1));
            GotoDlgCtrl(amongList());
        }
    }

    return 0;
}

LRESULT EventPartDialog::OnOpenAmong([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    EventPartDialog dialog(*_draft.among, resourceText(IDS_EVENT_ANY_OF), this);
    const INT_PTR answer = dialog.DoModal();

    if (answer == PICKING)
    {
        EndDialog(PICKING);
        return 0;
    }

    std::optional<size_t> line = _draft.amongLine;

    if (answer == IDOK)
    {
        _draft.edit.setAmong(line, _draft.among->edit.part());
        line = line.value_or(_draft.edit.among().size() - 1);
    }

    _draft.among.reset();
    placeSettings();

    if (SearchList* const list = amongList(); line.has_value() && list != nullptr)
    {
        list->pick(*line);
        // OK is Enter's again: the button that opened the box was, and is gone.
        GotoDlgCtrl(list);
    }

    return 0;
}
