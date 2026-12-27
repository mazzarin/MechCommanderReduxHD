#include "stdafx.h"
#include "ParameterFields.h"
#include "DialogLayout.h"
#include "DialogTheme.h"
#include "EditorTheme.h"
#include "resource.h"

namespace
{
    /// <summary>The label's style and id.</summary>
    inline constexpr DWORD LABEL_STYLE = WS_CHILD | WS_VISIBLE;
    inline constexpr UINT LABEL_ID = 0xffff;
    /// <summary>The number box, which takes digits.</summary>
    inline constexpr DWORD NUMBER_EDIT_STYLE = WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER;
    /// <summary>How much taller a list's rectangle is than its box, for its drop-down.</summary>
    inline constexpr int32_t LIST_DROP_HEIGHT = 0x32;
    /// <summary>The target box's styles and the pick button's.</summary>
    inline constexpr DWORD TARGET_EX_STYLE = WS_EX_NOPARENTNOTIFY | WS_EX_CONTROLPARENT;
    inline constexpr DWORD TARGET_STYLE = WS_TABSTOP | WS_CLIPCHILDREN | SS_NOPREFIX;
    // Port: Tab gets to it, which the original's went past.
    inline constexpr DWORD BUTTON_STYLE = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON;
    /// <summary>The target's pick button's id.</summary>
    inline constexpr UINT TARGET_BUTTON_ID = 0x75;
    /// <summary>The check box, under its label. Port: Tab gets to it, as to the button.</summary>
    inline constexpr DWORD CHECK_STYLE = WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX;
    /// <summary>The direction list.</summary>
    inline constexpr DWORD DIRECTION_STYLE = WS_CHILD | WS_VISIBLE | DROP_DOWN_STYLE;

    /// <summary>The window's font as a WPARAM, for WM_SETFONT.</summary>
    WPARAM fontOf(CWnd& window)
    {
        CFont* font = CFont::FromHandle(reinterpret_cast<HFONT>(window.SendMessage(WM_GETFONT, 0, 0)));
        return font != nullptr ? reinterpret_cast<WPARAM>(font->m_hObject) : 0;
    }

    /// <summary>
    /// Lays the box <paramref name="text"/> and the button <paramref name="pick"/> after it over the width of their
    /// <paramref name="field"/>: placed by its template, the button can end a pixel past it, cut off.
    /// </summary>
    void fillWidth(CWnd& field, int text, int pick)
    {
        CRect box;
        field.GetClientRect(box);
        CRect button = box;
        button.left = button.right - DialogLayout::across(field, DialogLayout::PICK_BUTTON_WIDTH);
        box.right = button.left - DialogLayout::across(field, DialogLayout::CLOSE_GAP);
        field.GetDlgItem(text)->MoveWindow(box);
        field.GetDlgItem(pick)->MoveWindow(button);
    }

    /// <summary>What is on each side of the text in a box for what was picked (drawPickedField), at the least.</summary>
    constexpr int PICKED_TEXT_MARGIN = 6;

    /// <summary>Whether <paramref name="text"/> is cut in <paramref name="box"/> of <paramref name="field"/>.</summary>
    bool isCut(const CWnd& field, const CRect& box, const CString& text)
    {
        CClientDC dc(CWnd::FromHandle(field.m_hWnd));
        CFont* const before = dc.SelectObject(field.GetFont());
        const int width = dc.GetTextExtent(text).cx;
        dc.SelectObject(before);
        return width > box.Width() - 2 * EditorTheme::get().scaled(PICKED_TEXT_MARGIN);
    }

    /// <summary>What <see cref="WM_EDITOR_PICKED"/> says was picked on the map, but for a path.</summary>
    MapPick pickOf(WPARAM wParam, LPARAM lParam)
    {
        return {.objectId = static_cast<uint32_t>(wParam), .point = *reinterpret_cast<const POINT*>(lParam)};
    }
}

BEGIN_MESSAGE_MAP(ParameterField, CWnd)
ON_WM_RBUTTONDOWN()
ON_MESSAGE(WM_EDITOR_PICK_LEFT, &ParameterField::OnPickLeft)
END_MESSAGE_MAP()

ParameterField::ParameterField(std::shared_ptr<ParameterEdit> edit) : _edit(std::move(edit))
{
}

ParameterField::~ParameterField() = default;

BOOL ParameterField::SetOccDialogInfo([[maybe_unused]] _AFX_OCC_DIALOG_INFO* pOccDialogInfo)
{
    return TRUE;
}

CRect ParameterField::labelPlace(const RECT& rect, const CWnd& dialog)
{
    CRect above = rect;
    above.bottom = rect.top - DialogLayout::down(dialog, DialogLayout::CLOSE_GAP);
    above.top = above.bottom - DialogLayout::down(dialog, DialogLayout::TEXT_HEIGHT);
    return above;
}

BOOL ParameterField::createLabel(const RECT& rect, CWnd* parent)
{
    label.Create(_edit->name(), LABEL_STYLE, labelPlace(rect, *parent), parent, LABEL_ID);
    label.SendMessage(WM_SETFONT, fontOf(*parent), TRUE);
    return TRUE;
}

void ParameterField::place(const RECT& rect, bool isShown)
{
    const CRect field(rect);
    SetWindowPos(nullptr, field.left, field.top, field.Width(), field.Height(),
                 SWP_NOZORDER | SWP_NOACTIVATE | (isShown ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

INT_PTR ParameterField::OnToolHitTest(CPoint point, TOOLINFO* pTI) const
{
    constexpr INT_PTR PICKED_TIP = 1;
    const CRect box = pickedBox();
    const CString text = _edit->text();

    if (box.PtInRect(point) == FALSE || !isCut(*this, box, text))
    {
        return -1;
    }

    if (pTI != nullptr)
    {
        pTI->hwnd = m_hWnd;
        pTI->uId = PICKED_TIP;
        pTI->rect = box;
        // MFC frees the text.
        pTI->lpszText = _strdup(text);
    }

    return PICKED_TIP;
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
    _edit->clear();
    Default();

    if (_changed)
    {
        _changed();
    }
}

BEGIN_MESSAGE_MAP(AreaField, ParameterField)
ON_COMMAND(IDC_OBJECTIVE_AREA_PICK, &AreaField::OnPickButton)
ON_MESSAGE(WM_EDITOR_PICKED, &AreaField::OnPicked)
END_MESSAGE_MAP()

AreaField::AreaField(std::shared_ptr<ParameterEdit> edit) : ParameterField(std::move(edit)), text(_edit->text())
{
}

BOOL AreaField::createField([[maybe_unused]] DWORD style, const RECT& rect, CWnd* parent, [[maybe_unused]] UINT id)
{
    CreateDlg(MAKEINTRESOURCE(IDD_OBJECTIVE_AREA_DIALOG), parent);
    SetWindowPos(nullptr, rect.left, rect.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    fillWidth(*this, IDC_OBJECTIVE_AREA_TEXT, IDC_OBJECTIVE_AREA_PICK);
    ShowWindow(SW_SHOW);
    UpdateData(FALSE);
    return createLabel(rect, parent);
}

void AreaField::DoDataExchange(CDataExchange* pDX)
{
    DDX_Text(pDX, IDC_OBJECTIVE_AREA_TEXT, text);
}

void AreaField::OnPickButton()
{
    requestPick(_edit->pickMode());
}

LRESULT AreaField::OnPicked(WPARAM wParam, LPARAM lParam)
{
    _edit->setPicked(pickOf(wParam, lParam));
    text = _edit->text();
    UpdateData(FALSE);
    showOwnerDialog();
    return 0;
}

BOOL NumberField::createField(DWORD style, const RECT& rect, CWnd* parent, UINT id)
{
    // The edge of the dialogs' own edit boxes; WS_BORDER's is drawn by the box itself, inside the theme's.
    CreateEx(WS_EX_CLIENTEDGE, "EDIT", nullptr, NUMBER_EDIT_STYLE, rect, parent, id);
    SendMessage(WM_SETFONT, fontOf(*CWnd::FromHandle(::GetParent(m_hWnd))), TRUE);
    SetWindowText(_edit->text());
    // The original passes its first argument, the style, as the label's (unused) style.
    static_cast<void>(style);
    return createLabel(rect, parent);
}

void NumberField::read()
{
    CString typed;
    GetWindowText(typed);
    _edit->setText(typed);
}

BEGIN_MESSAGE_MAP(PathField, ParameterField)
ON_COMMAND(IDC_BROWSE_FIELD_PICK, &PathField::OnPickButton)
ON_MESSAGE(WM_EDITOR_PICKED, &PathField::OnPicked)
END_MESSAGE_MAP()

PathField::PathField(std::shared_ptr<ParameterEdit> edit) : ParameterField(std::move(edit)), text(_edit->text())
{
}

BOOL PathField::createField([[maybe_unused]] DWORD style, const RECT& rect, CWnd* parent, [[maybe_unused]] UINT id)
{
    CreateDlg(MAKEINTRESOURCE(IDD_BROWSE_FIELD_DIALOG), parent);
    const CRect field(rect);
    SetWindowPos(nullptr, field.left, field.top, field.Width(), field.Height(), SWP_NOZORDER);
    fillWidth(*this, IDC_BROWSE_FIELD_TEXT, IDC_BROWSE_FIELD_PICK);
    ShowWindow(SW_SHOW);
    UpdateData(FALSE);
    EnableToolTips(TRUE);
    return createLabel(rect, parent);
}

CRect PathField::pickedBox() const
{
    CRect box;
    GetDlgItem(IDC_BROWSE_FIELD_TEXT)->GetWindowRect(&box);
    ScreenToClient(&box);
    return box;
}

void PathField::DoDataExchange(CDataExchange* pDX)
{
    DDX_Text(pDX, IDC_BROWSE_FIELD_TEXT, text);
}

void PathField::OnPickButton()
{
    requestPick(_edit->pickMode());
}

LRESULT PathField::OnPicked(WPARAM wParam, LPARAM lParam)
{
    const auto* const points = reinterpret_cast<const POINT*>(lParam);
    _edit->setPicked({.isPath = true, .path = {points, points + wParam}});
    text = _edit->text();
    UpdateData(FALSE);
    showOwnerDialog();
    return 0;
}

BEGIN_MESSAGE_MAP(TargetField, ParameterField)
ON_WM_CREATE()
ON_COMMAND(TARGET_BUTTON_ID, &TargetField::OnPickButton)
ON_MESSAGE(WM_EDITOR_PICKED, &TargetField::OnPicked)
ON_WM_NCHITTEST()
ON_WM_RBUTTONDOWN()
ON_WM_PAINT()
ON_WM_ERASEBKGND()
ON_MESSAGE(WM_SETTEXT, &TargetField::OnSetText)
END_MESSAGE_MAP()

BOOL TargetField::createField(DWORD style, const RECT& rect, CWnd* parent, UINT id)
{
    CreateEx(TARGET_EX_STYLE, "STATIC", nullptr, style | TARGET_STYLE, rect, parent, id, nullptr);

    if ((style & WS_VISIBLE) == 0)
    {
        ShowWindow(SW_HIDE);
    }

    EnableToolTips(TRUE);
    return createLabel(rect, parent);
}

void TargetField::takeKeys()
{
    // The dialog moves its mark for the button that Enter presses along with them.
    GetParent()->SendMessage(WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(button.m_hWnd), TRUE);
}

CRect TargetField::pickedBox() const
{
    CRect box;
    GetClientRect(&box);
    CRect pick;
    button.GetWindowRect(&pick);
    ScreenToClient(&pick);
    const CWnd* const dialog = CWnd::FromHandle(::GetParent(::GetParent(m_hWnd)));
    box.right = pick.left - DialogLayout::across(*dialog, DialogLayout::CLOSE_GAP);
    return box;
}

LRESULT TargetField::OnNcHitTest([[maybe_unused]] CPoint point)
{
    return HTCLIENT;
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

    SetWindowText(_edit->text());
    ShowWindow(SW_SHOW);
    return 0;
}

void TargetField::OnPaint()
{
    CRect client;
    GetClientRect(&client);
    CPaintDC dc(this);
    const BufferedPaint buffer(dc.m_hDC, client);
    fillRect(buffer.dc(), client, EditorTheme::get().colors().bar);
    CString name;
    GetWindowText(name);
    drawPickedField(m_hWnd, buffer.dc(), pickedBox(), name);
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
    requestPick(_edit->pickMode());
}

LRESULT TargetField::OnPicked(WPARAM wParam, LPARAM lParam)
{
    if (const MapPick pick = pickOf(wParam, lParam); !pick.isNothing())
    {
        _edit->setPicked(pick);
        SetWindowText(_edit->text());

        // Before the dialog comes back, as other fields may show now.
        if (_changed)
        {
            _changed();
        }
    }

    showOwnerDialog();
    return 0;
}

void TargetField::OnRButtonDown(UINT nFlags, CPoint point)
{
    SetWindowText(nullptr);
    ParameterField::OnRButtonDown(nFlags, point);
}

BOOL BoolField::createField(DWORD style, const RECT& rect, CWnd* parent, UINT id)
{
    // The original passes the box's style to the label too, which doesn't use it.
    static_cast<void>(style);
    createLabel(rect, parent);
    const BOOL created = Create("BUTTON", nullptr, CHECK_STYLE, rect, parent, id, nullptr);
    SendMessage(BM_SETCHECK, _edit->chosen() != 0 ? BST_CHECKED : BST_UNCHECKED, 0);
    return created;
}

void BoolField::read()
{
    _edit->choose(SendMessage(BM_GETCHECK, 0, 0) == BST_CHECKED ? 1 : 0);
}

BOOL DirectionField::createField(DWORD style, const RECT& rect, CWnd* parent, UINT id)
{
    CRect list = rect;
    list.bottom += LIST_DROP_HEIGHT;
    static_cast<void>(style);
    createLabel(rect, parent);
    const BOOL created = Create("ComboBox", nullptr, DIRECTION_STYLE, list, parent, id, nullptr);
    SendMessage(WM_SETFONT, fontOf(*parent), TRUE);

    for (const CString& name : _edit->choices())
    {
        SendMessage(CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(static_cast<LPCTSTR>(name)));
    }

    SendMessage(CB_SETCURSEL, static_cast<WPARAM>(_edit->chosen()), 0);
    return created;
}

void DirectionField::read()
{
    _edit->choose(static_cast<int32_t>(SendMessage(CB_GETCURSEL, 0, 0)));
}
