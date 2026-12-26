#include "stdafx.h"
#include "ParameterFields.h"
#include "DialogLayout.h"
#include "DialogTheme.h"
#include "EditorMap.h"
#include "EditorObject.h"
#include "EditorTheme.h"
#include "MapPickTool.h"
#include "ObjectLibrary.h"
#include "Parameter.h"
#include "StaticObject.h"
#include "mission/MCMissionSource.h"
#include "resource.h"

namespace
{
    /// <summary>The label's style and id.</summary>
    inline constexpr DWORD LABEL_STYLE = WS_CHILD | WS_VISIBLE;
    inline constexpr UINT LABEL_ID = 0xffff;
    /// <summary>A location's text and a number's.</summary>
    const char* const POINT_FORMAT = "(%ld, %ld)";
    const char* const NUMBER_FORMAT = "%ld";
    /// <summary>The number box: an edit box taking digits, or a list (disabled and hidden, as the original makes it).</summary>
    inline constexpr DWORD NUMBER_EDIT_STYLE = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER;
    inline constexpr DWORD NUMBER_LIST_STYLE = WS_DISABLED | WS_TABSTOP | DROP_DOWN_STYLE;
    /// <summary>How much taller a list's rectangle is than its box, for its drop-down.</summary>
    inline constexpr int32_t LIST_DROP_HEIGHT = 0x32;
    /// <summary>The numbers a number list offers after All.</summary>
    inline constexpr int32_t FIRST_LIST_NUMBER = 1;
    inline constexpr int32_t LIST_NUMBER_END = 0x32;
    /// <summary>The target box's styles and the pick button's.</summary>
    inline constexpr DWORD TARGET_EX_STYLE = WS_EX_NOPARENTNOTIFY | WS_EX_CONTROLPARENT;
    inline constexpr DWORD TARGET_STYLE = WS_TABSTOP | WS_CLIPCHILDREN | SS_NOPREFIX;
    inline constexpr DWORD BUTTON_STYLE = WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON;
    /// <summary>The target's pick button's id.</summary>
    inline constexpr UINT TARGET_BUTTON_ID = 0x75;
    /// <summary>The check box, under its label.</summary>
    inline constexpr DWORD CHECK_STYLE = WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX;
    /// <summary>The direction list.</summary>
    inline constexpr DWORD DIRECTION_STYLE = WS_CHILD | WS_VISIBLE | DROP_DOWN_STYLE;
    inline constexpr int32_t DIRECTION_COUNT = 8;

    /// <summary>The window's font as a WPARAM, for WM_SETFONT.</summary>
    WPARAM fontOf(CWnd& window)
    {
        CFont* font = CFont::FromHandle(reinterpret_cast<HFONT>(window.SendMessage(WM_GETFONT, 0, 0)));
        return font != nullptr ? reinterpret_cast<WPARAM>(font->m_hObject) : 0;
    }
}

BEGIN_MESSAGE_MAP(ParameterField, CWnd)
ON_WM_RBUTTONDOWN()
ON_MESSAGE(WM_EDITOR_PICK_LEFT, &ParameterField::OnPickLeft)
END_MESSAGE_MAP()

ParameterField::ParameterField(Parameter& parameter) : parameter(parameter)
{
}

ParameterField::~ParameterField() = default;

BOOL ParameterField::SetOccDialogInfo([[maybe_unused]] _AFX_OCC_DIALOG_INFO* pOccDialogInfo)
{
    return TRUE;
}

BOOL ParameterField::createLabel(const RECT& rect, CWnd* parent)
{
    CRect above = rect;
    above.bottom = rect.top - DialogLayout::down(*parent, DialogLayout::CLOSE_GAP);
    above.top = above.bottom - DialogLayout::down(*parent, DialogLayout::TEXT_HEIGHT);
    label.Create(parameter.name, LABEL_STYLE, above, parent, LABEL_ID);
    label.SendMessage(WM_SETFONT, fontOf(*parent), TRUE);
    return TRUE;
}

void ParameterField::requestPick(int32_t mode)
{
    // The original asks the thread for its main window and drops the answer.
    auto* frame = static_cast<CFrameWnd*>(AfxGetMainWnd());
    ::SendMessageA(frame->GetActiveView()->m_hWnd, WM_EDITOR_PICK, static_cast<WPARAM>(mode),
                   reinterpret_cast<LPARAM>(this));
}

void ParameterField::showOwnerDialog()
{
    CWnd::FromHandle(::GetParent(CWnd::FromHandle(::GetParent(m_hWnd))->m_hWnd))->ShowWindow(SW_SHOW);
}

LRESULT ParameterField::OnPickLeft([[maybe_unused]] WPARAM wParam, [[maybe_unused]] LPARAM lParam)
{
    showOwnerDialog();
    return 0;
}

void ParameterField::OnRButtonDown([[maybe_unused]] UINT nFlags, [[maybe_unused]] CPoint point)
{
    parameter.reset();
    Default();
}

BEGIN_MESSAGE_MAP(AreaField, ParameterField)
ON_COMMAND(IDC_OBJECTIVE_AREA_PICK, &AreaField::OnPickButton)
ON_MESSAGE(WM_EDITOR_PICKED, &AreaField::OnPicked)
END_MESSAGE_MAP()

AreaField::AreaField(AreaParameter& area) : ParameterField(area), area(area), x(area.x), y(area.y)
{
    if (area.x != -1)
    {
        text.Format(POINT_FORMAT, x, y);
    }
}

BOOL AreaField::createField([[maybe_unused]] DWORD style, const RECT& rect, CWnd* parent, [[maybe_unused]] UINT id)
{
    CreateDlg(MAKEINTRESOURCE(IDD_OBJECTIVE_AREA_DIALOG), parent);
    SetWindowPos(nullptr, rect.left, rect.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(SW_SHOW);
    UpdateData(FALSE);
    return createLabel(rect, parent);
}

bool AreaField::save(EditorMap& map)
{
    UpdateData(TRUE);

    if (x == -1 && y == -1)
    {
        return false;
    }

    int32_t col = 0;
    int32_t row = 0;

    if (!area.isSet())
    {
        // A new centre: the flag object goes on its cell, unless another area's is there.
        map.worldToCell(x, y, &col, &row);
        auto flag = std::make_unique<StaticObject>(flagObjectId(), col, row, 0);

        if (map.addObject(flag.get()))
        {
            flag.release();
        }
    }
    else
    {
        // The flag on the old centre's cell moves to the new one's.
        map.worldToCell(area.x, area.y, &col, &row);
        // EB-147 fixed: the original moves whatever stands there, a building too.
        EditorObject* flag = map.areaFlagAt(col, row);
        map.worldToCell(x, y, &col, &row);

        // EB-093: the original moves no object (null) as well.
        if (flag != nullptr)
        {
            map.moveObject(*flag, col, row);
        }
    }

    area.x = x;
    area.y = y;
    return true;
}

void AreaField::DoDataExchange(CDataExchange* pDX)
{
    DDX_Text(pDX, IDC_OBJECTIVE_AREA_TEXT, text);
}

void AreaField::OnPickButton()
{
    requestPick(PICK_LOCATION);
}

LRESULT AreaField::OnPicked([[maybe_unused]] WPARAM wParam, LPARAM lParam)
{
    const POINT& point = *reinterpret_cast<const POINT*>(lParam);

    // EB-204 fixed: the original takes a pick given up as the point (-1, -1).
    if (point.x != NOTHING_PICKED)
    {
        x = point.x;
        y = point.y;
        text.Format(POINT_FORMAT, x, y);
        UpdateData(FALSE);
    }

    showOwnerDialog();
    return 0;
}

NumberField::NumberField(NumberParameter& number, bool list) : ParameterField(number), number(number), list(list)
{
}

BOOL NumberField::createField(DWORD style, const RECT& rect, CWnd* parent, UINT id)
{
    CRect box = rect;

    if (!list)
    {
        // The edge of the dialogs' own edit boxes; WS_BORDER's is drawn by the box itself, inside the theme's.
        CreateEx(WS_EX_CLIENTEDGE, "EDIT", nullptr, NUMBER_EDIT_STYLE, box, parent, id);
    }
    else
    {
        box.bottom += LIST_DROP_HEIGHT;
        Create("COMBOBOX", nullptr, NUMBER_LIST_STYLE, box, parent, id, nullptr);
    }

    SendMessage(WM_SETFONT, fontOf(*CWnd::FromHandle(::GetParent(m_hWnd))), TRUE);
    CString all;
    all.LoadString(IDS_ALL);

    if (m_hWnd == nullptr || !list)
    {
        // Original behaviour: an edit box shows "All" as its number.
        CString value;
        value.Format(NUMBER_FORMAT, number.value);
        SetWindowText(value);
    }
    else
    {
        SendMessage(CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(static_cast<LPCTSTR>(all)));

        for (int32_t value = FIRST_LIST_NUMBER; value < LIST_NUMBER_END; value++)
        {
            char digits[0x100];
            _ltoa_s(value, digits, 10);
            SendMessage(CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(digits));
        }

        if (number.value == PARAMETER_ALL)
        {
            SendMessage(CB_SELECTSTRING, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(static_cast<LPCTSTR>(all)));
        }
        else
        {
            char digits[0x100];
            _ltoa_s(number.value, digits, 10);
            SendMessage(CB_SELECTSTRING, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(digits));
        }
    }

    // The original passes its first argument, the style, as the label's (unused) style.
    static_cast<void>(style);
    return createLabel(rect, parent);
}

bool NumberField::save([[maybe_unused]] EditorMap& map)
{
    CString value;
    GetWindowText(value);

    if (!value.IsEmpty())
    {
        CString all;
        all.LoadString(IDS_ALL);
        number.value = value == all ? PARAMETER_ALL : atol(value);
    }

    return true;
}

BEGIN_MESSAGE_MAP(PathField, ParameterField)
ON_COMMAND(IDC_BROWSE_FIELD_PICK, &PathField::OnPickButton)
ON_MESSAGE(WM_EDITOR_PICKED, &PathField::OnPicked)
END_MESSAGE_MAP()

PathField::PathField(PathParameter& path) : ParameterField(path), path(path)
{
    for (const LocationParameter& point : path.points)
    {
        CString part;
        part.Format(POINT_FORMAT, point.x, point.y);
        text += part;
        points.push_back({point.x, point.y});
    }
}

BOOL PathField::createField([[maybe_unused]] DWORD style, const RECT& rect, CWnd* parent, [[maybe_unused]] UINT id)
{
    CreateDlg(MAKEINTRESOURCE(IDD_BROWSE_FIELD_DIALOG), parent);
    CRect field(rect);
    SetWindowPos(nullptr, field.left, field.top, field.Width(), field.Height(), SWP_NOZORDER);
    // The box and its button fill the field's width.
    field.OffsetRect(-field.TopLeft());
    CRect pick = field;
    pick.left = pick.right - DialogLayout::across(*this, DialogLayout::PICK_BUTTON_WIDTH);
    field.right = pick.left - DialogLayout::across(*this, DialogLayout::CLOSE_GAP);
    GetDlgItem(IDC_BROWSE_FIELD_TEXT)->MoveWindow(field);
    GetDlgItem(IDC_BROWSE_FIELD_PICK)->MoveWindow(pick);
    ShowWindow(SW_SHOW);
    UpdateData(FALSE);
    return createLabel(rect, parent);
}

bool PathField::save([[maybe_unused]] EditorMap& map)
{
    UpdateData(TRUE);
    path.points.clear();

    for (const POINT& point : points)
    {
        LocationParameter location;
        location.x = point.x;
        location.y = point.y;
        path.points.push_back(location);
    }

    return true;
}

void PathField::DoDataExchange(CDataExchange* pDX)
{
    DDX_Text(pDX, IDC_BROWSE_FIELD_TEXT, text);
}

void PathField::OnPickButton()
{
    requestPick(PICK_PATH);
}

LRESULT PathField::OnPicked(WPARAM wParam, LPARAM lParam)
{
    if (wParam == 0)
    {
        showOwnerDialog();
        return 0;
    }

    text.Empty();
    points.clear();
    const auto* picked = reinterpret_cast<const POINT*>(lParam);

    for (WPARAM i = 0; i < wParam; i++)
    {
        CString part;
        part.Format(POINT_FORMAT, picked[i].x, picked[i].y);
        text += part;
        points.push_back(picked[i]);
    }

    UpdateData(FALSE);
    showOwnerDialog();
    return 0;
}

BEGIN_MESSAGE_MAP(TargetField, ParameterField)
ON_WM_CREATE()
ON_COMMAND(TARGET_BUTTON_ID, &TargetField::OnPickButton)
ON_MESSAGE(WM_EDITOR_PICKED, &TargetField::OnPicked)
ON_WM_RBUTTONDOWN()
ON_WM_PAINT()
ON_WM_ERASEBKGND()
ON_MESSAGE(WM_SETTEXT, &TargetField::OnSetText)
END_MESSAGE_MAP()

TargetField::TargetField(TargetParameter& target, int32_t filter, bool either)
    : ParameterField(target), target(target), filter(filter), either(either)
{
}

BOOL TargetField::createField(DWORD style, const RECT& rect, CWnd* parent, UINT id)
{
    CreateEx(TARGET_EX_STYLE, "STATIC", nullptr, style | TARGET_STYLE, rect, parent, id, nullptr);

    if ((style & WS_VISIBLE) == 0)
    {
        ShowWindow(SW_HIDE);
    }

    return createLabel(rect, parent);
}

BOOL TargetField::PreCreateWindow(CREATESTRUCT& cs)
{
    return CWnd::PreCreateWindow(cs);
}

int TargetField::OnCreate([[maybe_unused]] LPCREATESTRUCT lpCreateStruct)
{
    if (static_cast<int>(Default()) == -1)
    {
        return -1;
    }

    CRect rect;
    GetWindowRect(&rect);
    ScreenToClient(&rect);
    CWnd* dialog = CWnd::FromHandle(::GetParent(CWnd::FromHandle(::GetParent(m_hWnd))->m_hWnd));
    SendMessage(WM_SETFONT, fontOf(*dialog), TRUE);
    rect.left = rect.right - DialogLayout::across(*dialog, DialogLayout::PICK_BUTTON_WIDTH);
    button.Create("...", BUTTON_STYLE, rect, this, TARGET_BUTTON_ID);
    button.SendMessage(WM_SETFONT, fontOf(*this), TRUE);

    if (target.objectId != -1)
    {
        SetWindowText(targetName(static_cast<uint32_t>(target.objectId)));
    }

    ShowWindow(SW_SHOW);
    cellCol = target.cellCol;
    cellRow = target.cellRow;
    objectId = target.objectId;
    return 0;
}

void TargetField::OnPaint()
{
    CRect client;
    GetClientRect(&client);
    CPaintDC dc(this);
    const BufferedPaint buffer(dc.m_hDC, client);
    fillRect(buffer.dc(), client, EditorTheme::get().colors().bar);
    CRect pick;
    button.GetWindowRect(&pick);
    ScreenToClient(&pick);
    CWnd* dialog = CWnd::FromHandle(::GetParent(CWnd::FromHandle(::GetParent(m_hWnd))->m_hWnd));
    client.right = pick.left - DialogLayout::across(*dialog, DialogLayout::CLOSE_GAP);
    CString name;
    GetWindowText(name);
    drawPickedField(m_hWnd, buffer.dc(), client, name);
}

BOOL TargetField::OnEraseBkgnd([[maybe_unused]] CDC* pDC)
{
    return TRUE;
}

LRESULT TargetField::OnSetText(WPARAM wParam, LPARAM lParam)
{
    const LRESULT result = ::DefWindowProc(m_hWnd, WM_SETTEXT, wParam, lParam);
    Invalidate(FALSE);
    return result;
}

void TargetField::OnPickButton()
{
    // A structure target picks a structure, a unit target a unit.
    const int32_t kind = target.structure ? PICK_STRUCTURE : PICK_UNIT;
    requestPick((either ? PICK_UNIT_OR_STRUCTURE : kind) | filter << 0x10);
}

bool TargetField::save(EditorMap& map)
{
    if (either && objectId != -1)
    {
        target.structure = !isMoverClass(objectIdClass(static_cast<uint32_t>(objectId)));
    }

    if (isWallTargetId(static_cast<uint32_t>(objectId)))
    {
        target.cellCol = cellCol;
        target.cellRow = cellRow;
        target.objectId = objectId;
        return true;
    }

    if (const EditorObject* object = map.objectAt(cellCol, cellRow); object != nullptr)
    {
        target.cellCol = object->cellCol;
        target.cellRow = object->cellRow;
        target.objectId = objectId;
        return true;
    }

    target.objectId = -1;
    target.cellCol = -1;
    target.cellRow = -1;
    return true;
}

LRESULT TargetField::OnPicked(WPARAM wParam, LPARAM lParam)
{
    // EB-204 fixed: the original empties the field for a pick given up.
    if (const POINT& cell = *reinterpret_cast<const POINT*>(lParam); cell.x != NOTHING_PICKED)
    {
        cellCol = cell.x;
        cellRow = cell.y;
        const auto id = static_cast<uint32_t>(wParam);
        SetWindowText(targetName(id));
        objectId = static_cast<int32_t>(id);
        showOwnerDialog();

        // The next fields (the following targets) show once one is picked.
        if (CWnd* next = GetWindow(GW_HWNDNEXT); next != nullptr)
        {
            next->ShowWindow(SW_SHOW);

            if (CWnd* after = next->GetWindow(GW_HWNDNEXT); after != nullptr)
            {
                after->ShowWindow(SW_SHOW);
            }
        }
    }

    showOwnerDialog();
    return 0;
}

void TargetField::OnRButtonDown(UINT nFlags, CPoint point)
{
    SetWindowText(nullptr);
    ParameterField::OnRButtonDown(nFlags, point);
    cellCol = -1;
    cellRow = -1;
    objectId = -1;
}

BoolField::BoolField(BoolParameter& value) : ParameterField(value), value(value)
{
}

BOOL BoolField::createField(DWORD style, const RECT& rect, CWnd* parent, UINT id)
{
    // The original passes the box's style to the label too, which doesn't use it.
    static_cast<void>(style);
    createLabel(rect, parent);
    const BOOL created = Create("BUTTON", nullptr, CHECK_STYLE, rect, parent, id, nullptr);
    SendMessage(BM_SETCHECK, value.value ? BST_CHECKED : BST_UNCHECKED, 0);
    return created;
}

bool BoolField::save([[maybe_unused]] EditorMap& map)
{
    value.value = SendMessage(BM_GETCHECK, 0, 0) == BST_CHECKED;
    return true;
}

DirectionField::DirectionField(DirectionParameter& direction) : ParameterField(direction), direction(direction)
{
}

BOOL DirectionField::createField(DWORD style, const RECT& rect, CWnd* parent, UINT id)
{
    CRect list = rect;
    list.bottom += LIST_DROP_HEIGHT;
    static_cast<void>(style);
    createLabel(rect, parent);
    const BOOL created = Create("ComboBox", nullptr, DIRECTION_STYLE, list, parent, id, nullptr);
    SendMessage(WM_SETFONT, fontOf(*parent), TRUE);

    for (int32_t i = 0; i < DIRECTION_COUNT; i++)
    {
        CString name;
        name.LoadString(IDS_NORTH + i);
        SendMessage(CB_INSERTSTRING, static_cast<WPARAM>(i), reinterpret_cast<LPARAM>(static_cast<LPCTSTR>(name)));
    }

    SendMessage(CB_SETCURSEL, static_cast<WPARAM>(MCEscortDirection::Of(static_cast<int32_t>(direction.value))), 0);
    return created;
}

bool DirectionField::save([[maybe_unused]] EditorMap& map)
{
    const auto chosen = static_cast<int32_t>(SendMessage(CB_GETCURSEL, 0, 0));

    // One left as it is keeps its number, 1998's a few degrees off straight ahead.
    if (chosen != MCEscortDirection::Of(static_cast<int32_t>(direction.value)))
    {
        direction.value = MCEscortDirection::Degrees(chosen);
    }

    return true;
}
