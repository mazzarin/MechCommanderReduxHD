#include "stdafx.h"
#include "DialogTheme.h"
#include "EditorMessage.h"
#include "DialogLayout.h"
#include "EditorTheme.h"

#include <commctrl.h>
#include <map>

namespace
{
    /// <summary>The window classes themed.</summary>
    constexpr char DIALOG_CLASS[] = "#32770";
    constexpr char BUTTON_CLASS[] = "Button";
    constexpr char EDIT_CLASS[] = "Edit";
    constexpr char LIST_CLASS[] = "ListBox";
    constexpr char DROP_DOWN_CLASS[] = "ComboBox";
    constexpr char LIST_VIEW_CLASS[] = "SysListView32";
    constexpr char LIST_TITLES_CLASS[] = "SysHeader32";
    constexpr char STATIC_CLASS[] = "Static";
    constexpr char SLIDER_CLASS[] = "msctls_trackbar32";
    /// <summary>The window that fills the system's own newer dialogs, as the file dialogs.</summary>
    constexpr char DIRECT_UI_CLASS[] = "DirectUIHWND";
    /// <summary>Longer than any of the names.</summary>
    constexpr int CLASS_NAME_SIZE = 64;

    /// <summary>The id of the text in a system message box.</summary>
    constexpr int MESSAGE_TEXT_ID = 0xffff;
    /// <summary>Each window has one subclass of a kind.</summary>
    constexpr UINT_PTR SUBCLASS_ID = 1;

    // Sizes in pixels at the standard scale.
    constexpr int CORNER_RADIUS = 4;
    constexpr int MARK_SIZE = 15;
    constexpr int MARK_GAP = 6;
    constexpr int FIELD_PADDING = 6;
    constexpr int CHEVRON_WIDTH = 22;
    /// <summary>Before the text of a list's column, as the system draws it: the same at any scale.</summary>
    constexpr int LIST_TEXT_PADDING = 6;
    /// <summary>A line picked in a dark list, while the list has the keys and while it hasn't.</summary>
    constexpr COLORREF DARK_PICKED = RGB(0x3c, 0x60, 0x7a);
    constexpr COLORREF DARK_PICKED_IDLE = RGB(0x4d, 0x4d, 0x4d);
    /// <summary>A line of an open drop-down list, and the space around what marks the one the cursor is on.</summary>
    constexpr int LIST_LINE_HEIGHT = 24;
    constexpr int LIST_MARK_INSET = 2;
    /// <summary>The lines an open drop-down list shows; a longer one scrolls.</summary>
    constexpr int LIST_LINES = 18;
    constexpr int SLIDER_GROOVE = 5;
    constexpr int FOCUS_INSET = 3;
    /// <summary>The space over the buttons of a message box.</summary>
    constexpr int MESSAGE_BUTTON_MARGIN = 11;
    constexpr float DEFAULT_EDGE = 2.0f;

    HHOOK hook = nullptr;

    /// <summary>The window's class is <paramref name="name"/>.</summary>
    bool isClass(HWND window, const char* name)
    {
        char windowClass[CLASS_NAME_SIZE] = {};
        GetClassNameA(window, windowClass, CLASS_NAME_SIZE);
        return _stricmp(windowClass, name) == 0;
    }

    CString textOf(HWND window)
    {
        CString text;
        const int length = GetWindowTextLengthA(window);
        GetWindowTextA(window, text.GetBuffer(length + 1), length + 1);
        text.ReleaseBuffer();
        return text;
    }

    int scaled(int size)
    {
        return EditorTheme::get().scaled(size);
    }

    /// <summary>
    /// A brush of <paramref name="color"/>, kept until the editor ends. (A control may paint with it in a DC of its own,
    /// where the stock DC_BRUSH is white.)
    /// </summary>
    HBRUSH brushOf(COLORREF color)
    {
        static std::map<COLORREF, HBRUSH> brushes;
        const auto [brush, added] = brushes.try_emplace(color, nullptr);

        if (added)
        {
            brush->second = CreateSolidBrush(color);
        }

        return brush->second;
    }

    /// <summary>Sets a control's text and ground in <paramref name="dc"/>, and gives the brush of the ground.</summary>
    LRESULT colorControl(HDC dc, COLORREF text, COLORREF ground)
    {
        SetTextColor(dc, text);
        SetBkColor(dc, ground);
        return reinterpret_cast<LRESULT>(brushOf(ground));
    }

    /// <summary>
    /// Paints <paramref name="control"/> on a dialog's ground: <paramref name="draw"/> takes the DC, with the control's
    /// font, and its client area.
    /// </summary>
    template <typename Draw> void paintControl(HWND control, const Draw& draw)
    {
        PAINTSTRUCT paint;
        const HDC target = BeginPaint(control, &paint);
        RECT client;
        GetClientRect(control, &client);

        {
            const BufferedPaint buffer(target, client);
            const HDC dc = buffer.dc();
            fillRect(dc, client, EditorTheme::get().colors().bar);
            const auto font = reinterpret_cast<HFONT>(SendMessageA(control, WM_GETFONT, 0, 0));
            const HGDIOBJ oldFont =
                SelectObject(dc, font != nullptr ? static_cast<HGDIOBJ>(font) : GetStockObject(DEFAULT_GUI_FONT));
            SetBkMode(dc, TRANSPARENT);
            draw(dc, client);
            SelectObject(dc, oldFont);
        }

        EndPaint(control, &paint);
    }

    /// <summary>The control hides its shortcut's underline or its focus mark, as until the first key.</summary>
    bool hidesCue(HWND control, UINT cue)
    {
        return (SendMessageA(control, WM_QUERYUISTATE, 0, 0) & cue) != 0;
    }

    /// <summary>DrawText's flag for the control's shortcut underline.</summary>
    UINT prefixFlag(HWND control)
    {
        return hidesCue(control, UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0;
    }

    /// <summary>Whether to mark the control as the one the keys go to.</summary>
    bool showsFocus(HWND control)
    {
        return GetFocus() == control && !hidesCue(control, UISF_HIDEFOCUS);
    }

    void drawFocus(HDC dc, RECT rect)
    {
        const COLORREF color = EditorTheme::get().colors().dimText;
        SetDCBrushColor(dc, color);
        FrameRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    /// <summary>
    /// Whether the cursor is over the control and it can be used. Windows keeps this for its own buttons alone, and not in
    /// high contrast.
    /// </summary>
    bool isHot(HWND control)
    {
        POINT cursor;
        return IsWindowEnabled(control) && GetCursorPos(&cursor) && WindowFromPoint(cursor) == control;
    }

    /// <summary>Has <paramref name="control"/> painted again as the cursor comes over it and as it leaves.</summary>
    void trackCursor(HWND control, UINT message)
    {
        // The control the cursor is over.
        static HWND over = nullptr;

        if (message == WM_MOUSEMOVE && over != control)
        {
            over = control;
            TRACKMOUSEEVENT leave = {sizeof(leave), TME_LEAVE, control, 0};
            TrackMouseEvent(&leave);
            InvalidateRect(control, nullptr, FALSE);
        }
        else if ((message == WM_MOUSELEAVE || message == WM_NCDESTROY) && over == control)
        {
            over = nullptr;
            InvalidateRect(control, nullptr, FALSE);
        }
    }

    /// <summary>The messages after which a button or drop-down list looks different.</summary>
    bool changesLook(UINT message)
    {
        switch (message)
        {
            case BM_SETSTATE:
            case BM_SETCHECK:
            case BM_SETSTYLE:
            case CB_SETCURSEL:
            case CB_SELECTSTRING:
            case CB_RESETCONTENT:
            case WM_SETTEXT:
            case WM_ENABLE:
            case WM_SETFOCUS:
            case WM_KILLFOCUS:
            case WM_UPDATEUISTATE:
            case WM_LBUTTONUP:
                return true;
            default:
                return false;
        }
    }

    /// <summary>
    /// What the controls that are painted whole share: no ground of their own, painted by <paramref name="paint"/>, and
    /// again after what changes them.
    /// </summary>
    LRESULT paintedProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, SUBCLASSPROC proc,
                        void (*paint)(HWND window))
    {
        trackCursor(window, message);

        switch (message)
        {
            case WM_PAINT:
            {
                paint(window);
                return 0;
            }

            case WM_ERASEBKGND:
                return TRUE;

            case WM_NCDESTROY:
            {
                RemoveWindowSubclass(window, proc, SUBCLASS_ID);
                break;
            }

            default:
                break;
        }

        const LRESULT result = DefSubclassProc(window, message, wParam, lParam);

        if (changesLook(message))
        {
            InvalidateRect(window, nullptr, FALSE);
        }

        return result;
    }

    void paintPushButton(HWND button)
    {
        paintControl(button,
                     [button](HDC dc, const RECT& client)
                     {
                         const EditorTheme& theme = EditorTheme::get();
                         const ThemeColors& colors = theme.colors();
                         const LRESULT state = SendMessageA(button, BM_GETSTATE, 0, 0);
                         const bool enabled = IsWindowEnabled(button) != FALSE;
                         const bool isDefault = (GetWindowLongA(button, GWL_STYLE) & BS_TYPEMASK) == BS_DEFPUSHBUTTON;
                         COLORREF fill = colors.field;
                         const bool accented = isDefault && enabled;
                         COLORREF edge = accented ? colors.accent : colors.edge;

                         if ((state & BST_PUSHED) != 0)
                         {
                             fill = colors.on;
                         }
                         else if (isHot(button))
                         {
                             fill = colors.hover;
                             edge = theme.hotEdge(edge);
                         }

                         fillRounded(dc, client, scaled(CORNER_RADIUS), fill, edge, accented ? DEFAULT_EDGE : 1.0f);
                         SetTextColor(dc, enabled ? colors.text : colors.disabledText);
                         RECT text = client;
                         DrawTextA(dc, textOf(button), -1, &text,
                                   DT_CENTER | DT_VCENTER | DT_SINGLELINE | prefixFlag(button));

                         if (showsFocus(button))
                         {
                             InflateRect(&text, -scaled(FOCUS_INSET), -scaled(FOCUS_INSET));
                             drawFocus(dc, text);
                         }
                     });
    }

    LRESULT CALLBACK pushButtonProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                    [[maybe_unused]] UINT_PTR id, [[maybe_unused]] DWORD_PTR data)
    {
        return paintedProc(window, message, wParam, lParam, &pushButtonProc, &paintPushButton);
    }

    void paintChoice(HWND button)
    {
        paintControl(button,
                     [button](HDC dc, const RECT& client)
                     {
                         const ThemeColors& colors = EditorTheme::get().colors();
                         const auto style = static_cast<DWORD>(GetWindowLongA(button, GWL_STYLE));
                         const DWORD type = style & BS_TYPEMASK;
                         const bool enabled = IsWindowEnabled(button) != FALSE;
                         const bool chosen = SendMessageA(button, BM_GETCHECK, 0, 0) == BST_CHECKED;
                         const bool hot = isHot(button);
                         const int size = (std::min)(scaled(MARK_SIZE), static_cast<int>(client.bottom));
                         const bool markRight = (style & BS_LEFTTEXT) != 0;
                         const int left = markRight ? client.right - size : 0;
                         const int top = (client.bottom - size) / 2;
                         const RECT mark = {left, top, left + size, top + size};

                         if (type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON)
                         {
                             drawRadioMark(dc, mark, chosen, enabled, hot);
                         }
                         else
                         {
                             drawCheckMark(dc, mark, chosen, enabled, hot);
                         }

                         RECT text = client;

                         if (markRight)
                         {
                             text.right = left - scaled(MARK_GAP);
                         }
                         else
                         {
                             text.left = size + scaled(MARK_GAP);
                         }

                         const CString label = textOf(button);
                         SetTextColor(dc, enabled ? colors.text : colors.disabledText);
                         DrawTextA(dc, label, -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | prefixFlag(button));

                         if (showsFocus(button))
                         {
                             SIZE extent;
                             GetTextExtentPoint32A(dc, label, label.GetLength(), &extent);
                             const RECT around = {text.left - 2, (client.bottom - extent.cy) / 2,
                                                  (std::min)(text.left + extent.cx + 2, client.right),
                                                  (client.bottom + extent.cy) / 2};
                             drawFocus(dc, around);
                         }
                     });
    }

    LRESULT CALLBACK choiceProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                                [[maybe_unused]] DWORD_PTR data)
    {
        return paintedProc(window, message, wParam, lParam, &choiceProc, &paintChoice);
    }

    /// <summary>The text of line <paramref name="index"/> of a drop-down list.</summary>
    CString dropDownText(HWND list, WPARAM index)
    {
        const LRESULT length = SendMessageA(list, CB_GETLBTEXTLEN, index, 0);
        CString text;

        if (length > 0)
        {
            SendMessageA(list, CB_GETLBTEXT, index,
                         reinterpret_cast<LPARAM>(text.GetBufferSetLength(static_cast<int>(length))));
            text.ReleaseBuffer();
        }

        return text;
    }

    void paintDropDown(HWND list)
    {
        paintControl(list,
                     [list](HDC dc, const RECT& client)
                     {
                         const EditorTheme& theme = EditorTheme::get();
                         const ThemeColors& colors = theme.colors();
                         const bool enabled = IsWindowEnabled(list) != FALSE;
                         const bool open = SendMessageA(list, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
                         const bool lit = isHot(list) || open;
                         const COLORREF edge = lit ? theme.hotEdge(colors.edge) : colors.edge;
                         fillRounded(dc, client, scaled(CORNER_RADIUS), lit ? colors.hover : colors.field,
                                     GetFocus() == list ? colors.accent : edge);
                         RECT chevron = client;
                         chevron.left = client.right - scaled(CHEVRON_WIDTH);
                         drawChevron(dc, chevron, enabled ? colors.dimText : colors.disabledText);
                         const LRESULT chosen = SendMessageA(list, CB_GETCURSEL, 0, 0);

                         if (chosen == CB_ERR)
                         {
                             return;
                         }

                         RECT text = client;
                         text.left += scaled(FIELD_PADDING);
                         text.right = chevron.left;
                         SetTextColor(dc, enabled ? colors.text : colors.disabledText);
                         DrawTextA(dc, dropDownText(list, static_cast<WPARAM>(chosen)), -1, &text,
                                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                     });
    }

    /// <summary>
    /// Makes a closed drop-down list <paramref name="height"/> pixels tall, or as tall as a dialog's other fields for 0,
    /// and its lines as tall as every list's.
    /// </summary>
    void sizeDropDown(HWND list, int height)
    {
        RECT field = {0, 0, 0, DialogLayout::FIELD_HEIGHT};
        RECT window;

        if ((height == 0 && !MapDialogRect(GetParent(list), &field)) || !GetWindowRect(list, &window))
        {
            return;
        }

        const auto closed = static_cast<WPARAM>(-1);
        const LRESULT border = window.bottom - window.top - SendMessageA(list, CB_GETITEMHEIGHT, closed, 0);
        SendMessageA(list, CB_SETITEMHEIGHT, closed, (height == 0 ? field.bottom : height) - border);
        SendMessageA(list, CB_SETITEMHEIGHT, 0, scaled(LIST_LINE_HEIGHT));
        SendMessageA(list, CB_SETMINVISIBLE, LIST_LINES, 0);
    }

    /// <summary>
    /// Draws a line of an open drop-down list on its field's ground, its text under the field's. The closed field is
    /// painted whole by <see cref="paintDropDown"/>.
    /// </summary>
    void drawListLine(const DRAWITEMSTRUCT& line)
    {
        if ((line.itemState & ODS_COMBOBOXEDIT) != 0)
        {
            InvalidateRect(line.hwndItem, nullptr, FALSE);
            return;
        }

        const ThemeColors& colors = EditorTheme::get().colors();
        fillRect(line.hDC, line.rcItem, colors.field);

        if (line.itemID == static_cast<UINT>(-1))
        {
            return;
        }

        if ((line.itemState & ODS_SELECTED) != 0)
        {
            RECT mark = line.rcItem;
            InflateRect(&mark, -scaled(LIST_MARK_INSET), -1);
            fillRounded(line.hDC, mark, scaled(CORNER_RADIUS), colors.on, colors.accent);
        }

        // The list's border is outside its lines.
        RECT text = line.rcItem;
        text.left += scaled(FIELD_PADDING) - GetSystemMetrics(SM_CXBORDER);
        SetBkMode(line.hDC, TRANSPARENT);
        SetTextColor(line.hDC, colors.text);
        DrawTextA(line.hDC, dropDownText(line.hwndItem, line.itemID), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    /// <summary>Draws an open list's border in <paramref name="dc"/>, the window's: a field's.</summary>
    void drawListBorder(HWND list, HDC dc)
    {
        RECT rect;
        GetWindowRect(list, &rect);
        OffsetRect(&rect, -rect.left, -rect.top);
        FrameRect(dc, &rect, brushOf(EditorTheme::get().colors().edge));
    }

    /// <summary>The list a drop-down opens: its own painting, with the theme's border.</summary>
    LRESULT CALLBACK openListProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                                  [[maybe_unused]] DWORD_PTR data)
    {
        const LRESULT result = DefSubclassProc(window, message, wParam, lParam);

        switch (message)
        {
            case WM_NCPAINT:
            {
                const HDC dc = GetWindowDC(window);
                drawListBorder(window, dc);
                ReleaseDC(window, dc);
                break;
            }

            // Windows slides the list open from a picture of it.
            case WM_PRINT:
            {
                if ((lParam & PRF_NONCLIENT) != 0)
                {
                    drawListBorder(window, reinterpret_cast<HDC>(wParam));
                }

                break;
            }

            case WM_NCDESTROY:
            {
                RemoveWindowSubclass(window, &openListProc, SUBCLASS_ID);
                break;
            }

            default:
                break;
        }

        return result;
    }

    /// <summary>A drop-down list, <paramref name="height"/> pixels tall or, for 0, as a dialog's fields.</summary>
    LRESULT CALLBACK dropDownProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                                  DWORD_PTR height)
    {
        // The list it opens asks it for its colours.
        if (message == WM_CTLCOLORLISTBOX)
        {
            const ThemeColors& colors = EditorTheme::get().colors();
            return colorControl(reinterpret_cast<HDC>(wParam), colors.text, colors.field);
        }

        const LRESULT result = paintedProc(window, message, wParam, lParam, &dropDownProc, &paintDropDown);

        // It takes its height from its font.
        if (message == WM_SETFONT)
        {
            sizeDropDown(window, static_cast<int>(height));
        }

        return result;
    }

    /// <summary>Draws a group box: its caption alone, as the layout has no frames.</summary>
    void paintGroup(HWND group)
    {
        const ThemeColors& colors = EditorTheme::get().colors();
        PAINTSTRUCT paint;
        const HDC dc = BeginPaint(group, &paint);
        const auto font = reinterpret_cast<HFONT>(SendMessageA(group, WM_GETFONT, 0, 0));
        const HGDIOBJ oldFont =
            SelectObject(dc, font != nullptr ? static_cast<HGDIOBJ>(font) : GetStockObject(DEFAULT_GUI_FONT));
        const CString caption = textOf(group);
        RECT text = {};
        DrawTextA(dc, caption, -1, &text, DT_CALCRECT | DT_SINGLELINE);
        fillRect(dc, text, colors.bar);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, IsWindowEnabled(group) ? colors.text : colors.disabledText);
        DrawTextA(dc, caption, -1, &text, DT_SINGLELINE | prefixFlag(group));
        SelectObject(dc, oldFont);
        EndPaint(group, &paint);
    }

    LRESULT CALLBACK groupProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                               [[maybe_unused]] DWORD_PTR data)
    {
        return paintedProc(window, message, wParam, lParam, &groupProc, &paintGroup);
    }

    /// <summary>Draws a static that is a line or a frame.</summary>
    void paintLine(HWND line)
    {
        PAINTSTRUCT paint;
        const HDC dc = BeginPaint(line, &paint);
        RECT client;
        GetClientRect(line, &client);
        SetDCBrushColor(dc, EditorTheme::get().colors().edge);
        FrameRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        EndPaint(line, &paint);
    }

    LRESULT CALLBACK lineProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                              [[maybe_unused]] DWORD_PTR data)
    {
        return paintedProc(window, message, wParam, lParam, &lineProc, &paintLine);
    }

    /// <summary>A static that shows what was picked, in a box as a field's.</summary>
    bool isPickedField(HWND control)
    {
        return isClass(control, STATIC_CLASS) && (GetWindowLongA(control, GWL_EXSTYLE) & WS_EX_CLIENTEDGE) != 0;
    }

    void paintPickedField(HWND field)
    {
        paintControl(field, [field](HDC dc, const RECT& client) { drawPickedField(field, dc, client, textOf(field)); });
    }

    LRESULT CALLBACK pickedFieldProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                     [[maybe_unused]] UINT_PTR id, [[maybe_unused]] DWORD_PTR data)
    {
        return paintedProc(window, message, wParam, lParam, &pickedFieldProc, &paintPickedField);
    }

    /// <summary>A static that is words, as a field's label.</summary>
    bool isLabel(HWND control)
    {
        const LONG type = GetWindowLongA(control, GWL_STYLE) & SS_TYPEMASK;
        return type == SS_LEFT || type == SS_CENTER || type == SS_RIGHT;
    }

    /// <summary>Draws a greyed label in one colour, where an enabled one's words are.</summary>
    void paintGreyedLabel(HWND label)
    {
        paintControl(label,
                     [label](HDC dc, const RECT& client)
                     {
                         const LONG style = GetWindowLongA(label, GWL_STYLE);
                         const LONG type = style & SS_TYPEMASK;
                         UINT format = DT_WORDBREAK | DT_EXPANDTABS;
                         format |= type == SS_CENTER ? DT_CENTER : type == SS_RIGHT ? DT_RIGHT : DT_LEFT;
                         format |= (style & SS_NOPREFIX) != 0 ? DT_NOPREFIX : prefixFlag(label);
                         SetTextColor(dc, EditorTheme::get().colors().disabledText);
                         RECT text = client;
                         DrawTextA(dc, textOf(label), -1, &text, format);
                     });
    }

    /// <summary>
    /// The labels: their own painting until they are greyed. The system lays white letters under a greyed label's, which
    /// smears it on a dark ground.
    /// </summary>
    LRESULT CALLBACK labelProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                               [[maybe_unused]] DWORD_PTR data)
    {
        if (IsWindowEnabled(window) == FALSE)
        {
            return paintedProc(window, message, wParam, lParam, &labelProc, &paintGreyedLabel);
        }

        if (message == WM_NCDESTROY)
        {
            RemoveWindowSubclass(window, &labelProc, SUBCLASS_ID);
        }

        return DefSubclassProc(window, message, wParam, lParam);
    }

    /// <summary>An edit box of one line.</summary>
    bool isLineEdit(HWND control)
    {
        return isClass(control, EDIT_CLASS) && (GetWindowLongA(control, GWL_STYLE) & ES_MULTILINE) == 0;
    }

    /// <summary>
    /// Leaves an edit box's client area, <paramref name="area"/>, only its line's: in the middle, as far from the sides
    /// as a drop-down list's text. (The system puts the line at the top.) <paramref name="edge"/> is the width of the
    /// edge the area is inside.
    /// </summary>
    void insetLine(HWND edit, RECT& area, int edge)
    {
        const HDC dc = GetDC(edit);
        const auto font = reinterpret_cast<HFONT>(SendMessageA(edit, WM_GETFONT, 0, 0));
        const HGDIOBJ oldFont =
            SelectObject(dc, font != nullptr ? static_cast<HGDIOBJ>(font) : GetStockObject(DEFAULT_GUI_FONT));
        TEXTMETRICA metrics = {};
        GetTextMetricsA(dc, &metrics);
        SelectObject(dc, oldFont);
        ReleaseDC(edit, dc);
        const int above = (std::max)(0L, (area.bottom - area.top - metrics.tmHeight) / 2);
        // An edit box keeps a border's width of its own beside its line.
        const int beside = (std::max)(0, scaled(FIELD_PADDING) - edge - GetSystemMetrics(SM_CXBORDER));

        if (area.right - area.left > beside * 2)
        {
            area.left += beside;
            area.right -= beside;
        }

        area.top += above;
        area.bottom = (std::min)(area.bottom, area.top + metrics.tmHeight);
    }

    /// <summary>Takes away the margins a font gives an edit box beside its line, which <see cref="insetLine"/> places.</summary>
    void clearMargins(HWND edit)
    {
        if (isLineEdit(edit))
        {
            SendMessageA(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        }
    }

    /// <summary>Has a window work out its client area again.</summary>
    void remeasure(HWND window)
    {
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    /// <summary>Draws all of a one-line edit box but its line: a field's box, as a drop-down list's.</summary>
    void drawLineBorder(HWND edit)
    {
        const ThemeColors& colors = EditorTheme::get().colors();
        const HDC dc = GetWindowDC(edit);
        RECT window;
        GetWindowRect(edit, &window);
        RECT line;
        GetClientRect(edit, &line);
        MapWindowPoints(edit, nullptr, reinterpret_cast<POINT*>(&line), 2);
        OffsetRect(&line, -window.left, -window.top);
        OffsetRect(&window, -window.left, -window.top);
        ExcludeClipRect(dc, line.left, line.top, line.right, line.bottom);
        fillRect(dc, window, colors.bar);
        fillRounded(dc, window, scaled(CORNER_RADIUS), colors.field, GetFocus() == edit ? colors.accent : colors.edge);
        ReleaseDC(edit, dc);
    }

    /// <summary>Draws the border of a list or a box of many lines over the system's: a line, the field's colour in it.</summary>
    void drawBorder(HWND field)
    {
        if (isLineEdit(field))
        {
            drawLineBorder(field);
            return;
        }

        const LONG style = GetWindowLongA(field, GWL_STYLE);
        const LONG exStyle = GetWindowLongA(field, GWL_EXSTYLE);
        const int width = ((style & WS_BORDER) != 0 ? GetSystemMetrics(SM_CXBORDER) : 0) +
                          ((exStyle & WS_EX_CLIENTEDGE) != 0 ? GetSystemMetrics(SM_CXEDGE) : 0) +
                          ((exStyle & WS_EX_STATICEDGE) != 0 ? GetSystemMetrics(SM_CXBORDER) : 0);

        if (width == 0)
        {
            return;
        }

        const ThemeColors& colors = EditorTheme::get().colors();
        const HDC dc = GetWindowDC(field);
        RECT rect;
        GetWindowRect(field, &rect);
        OffsetRect(&rect, -rect.left, -rect.top);
        const auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, colors.field);

        for (int i = 1; i < width; i++)
        {
            RECT inner = rect;
            InflateRect(&inner, -i, -i);
            FrameRect(dc, &inner, brush);
        }

        SetDCBrushColor(dc, GetFocus() == field ? colors.accent : colors.edge);
        FrameRect(dc, &rect, brush);
        ReleaseDC(field, dc);
    }

    /// <summary>The edit boxes and lists: their own painting, with the theme's border.</summary>
    LRESULT CALLBACK fieldProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                               [[maybe_unused]] DWORD_PTR data)
    {
        if (message == WM_NCCALCSIZE && isLineEdit(window))
        {
            RECT& area = wParam != FALSE ? reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0]
                                         : *reinterpret_cast<RECT*>(lParam);
            const int left = area.left;
            const LRESULT answer = DefSubclassProc(window, message, wParam, lParam);
            insetLine(window, area, area.left - left);
            return answer;
        }

        const LRESULT result = DefSubclassProc(window, message, wParam, lParam);

        switch (message)
        {
            // The room round the line is the edit box's too.
            case WM_NCHITTEST:
                return isLineEdit(window) && result != HTTRANSPARENT ? HTCLIENT : result;

            case WM_SETFONT:
            {
                clearMargins(window);
                remeasure(window);
                break;
            }

            case WM_NCPAINT:
            case WM_SETFOCUS:
            case WM_KILLFOCUS:
            {
                drawBorder(window);
                break;
            }

            case WM_NCDESTROY:
            {
                RemoveWindowSubclass(window, &fieldProc, SUBCLASS_ID);
                break;
            }

            default:
                break;
        }

        return result;
    }

    /// <summary>Draws the titles of a list's columns, over a line.</summary>
    void paintListTitles(HWND titles)
    {
        paintControl(titles,
                     [titles](HDC dc, const RECT& client)
                     {
                         // Longer than any title.
                         constexpr int TITLE_SIZE = 64;
                         const ThemeColors& colors = EditorTheme::get().colors();
                         RECT line = client;
                         line.top = line.bottom - 1;
                         fillRect(dc, line, colors.edge);
                         SetTextColor(dc, colors.text);

                         for (int column = 0; column < Header_GetItemCount(titles); column++)
                         {
                             char title[TITLE_SIZE] = {};
                             HDITEMA item = {};
                             item.mask = HDI_TEXT;
                             item.pszText = title;
                             item.cchTextMax = TITLE_SIZE;
                             RECT text;

                             if (SendMessageA(titles, HDM_GETITEMA, static_cast<WPARAM>(column),
                                              reinterpret_cast<LPARAM>(&item)) == FALSE ||
                                 !Header_GetItemRect(titles, column, &text))
                             {
                                 continue;
                             }

                             // Over the column's own text.
                             text.left += LIST_TEXT_PADDING;
                             DrawTextA(dc, title, -1, &text,
                                       DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                         }
                     });
    }

    LRESULT CALLBACK listTitlesProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                    [[maybe_unused]] UINT_PTR id, [[maybe_unused]] DWORD_PTR data)
    {
        return paintedProc(window, message, wParam, lParam, &listTitlesProc, &paintListTitles);
    }

    /// <summary>Paints a message box's ground: its text's, and the strip its buttons are on.</summary>
    void paintMessageBox(HWND box)
    {
        const ThemeColors& colors = EditorTheme::get().colors();
        PAINTSTRUCT paint;
        const HDC dc = BeginPaint(box, &paint);
        RECT text;
        GetClientRect(box, &text);
        RECT strip = text;

        if (const HWND button = FindWindowExA(box, nullptr, BUTTON_CLASS, nullptr); button != nullptr)
        {
            RECT rect;
            GetWindowRect(button, &rect);
            MapWindowPoints(nullptr, box, reinterpret_cast<POINT*>(&rect), 2);
            strip.top = rect.top - scaled(MESSAGE_BUTTON_MARGIN);
        }

        text.bottom = strip.top;
        fillRect(dc, text, colors.pane);
        fillRect(dc, strip, colors.bar);
        EndPaint(box, &paint);
    }

    /// <summary>Paints a slider's parts as it asks its dialog to; what the dialog answers it.</summary>
    LRESULT drawSlider(const NMCUSTOMDRAW& part)
    {
        if (part.dwDrawStage == CDDS_PREPAINT)
        {
            return CDRF_NOTIFYITEMDRAW;
        }

        if (part.dwDrawStage != CDDS_ITEMPREPAINT)
        {
            return CDRF_DODEFAULT;
        }

        const ThemeColors& colors = EditorTheme::get().colors();

        if (part.dwItemSpec == TBCD_CHANNEL)
        {
            RECT groove = part.rc;
            const int middle = (groove.top + groove.bottom) / 2;
            groove.top = middle - scaled(SLIDER_GROOVE) / 2;
            groove.bottom = groove.top + scaled(SLIDER_GROOVE);
            fillRounded(part.hdc, groove, scaled(SLIDER_GROOVE) / 2, colors.field, colors.edge);
            return CDRF_SKIPDEFAULT;
        }

        if (part.dwItemSpec == TBCD_THUMB)
        {
            const bool held = (part.uItemState & (CDIS_SELECTED | CDIS_HOT)) != 0;
            fillRounded(part.hdc, part.rc, scaled(CORNER_RADIUS), held ? colors.text : colors.accent, colors.edge);
            return CDRF_SKIPDEFAULT;
        }

        return CDRF_DODEFAULT;
    }

    /// <summary>
    /// Draws the picture of <paramref name="list"/>'s line <paramref name="item"/> again on <paramref name="ground"/>, the
    /// line's: the system draws it on the list's.
    /// </summary>
    void drawPictureOn(HDC dc, HWND list, int item, COLORREF ground)
    {
        const HIMAGELIST pictures = ListView_GetImageList(list, LVSIL_SMALL);
        LVITEM shown = {};
        shown.mask = LVIF_IMAGE;
        shown.iItem = item;
        RECT place = {};
        int width = 0;
        int height = 0;

        if (pictures == nullptr || !ListView_GetItem(list, &shown) || shown.iImage < 0 ||
            !ListView_GetItemRect(list, item, &place, LVIR_ICON) || !ImageList_GetIconSize(pictures, &width, &height))
        {
            return;
        }

        fillRect(dc, place, ground);
        ImageList_DrawEx(pictures, shown.iImage, dc, place.left, (place.top + place.bottom - height) / 2, 0, 0,
                         CLR_NONE, CLR_NONE, ILD_TRANSPARENT);
    }

    /// <summary>How far in <paramref name="list"/>'s line <paramref name="item"/> starts, in pixels.</summary>
    int indentOf(HWND list, int item)
    {
        LVITEM shown = {};
        shown.mask = LVIF_INDENT;
        shown.iItem = item;
        int width = 0;
        int height = 0;
        // Counted in pictures.
        const bool isKnown = ListView_GetItem(list, &shown) &&
                             ImageList_GetIconSize(ListView_GetImageList(list, LVSIL_SMALL), &width, &height);
        return isKnown ? shown.iIndent * width : 0;
    }

    /// <summary>
    /// Answers a list's custom drawing. In dark colours the lines picked are the theme's: the system draws them near white,
    /// as its dark theme has no list's.
    /// </summary>
    LRESULT drawListView(NMLVCUSTOMDRAW& draw)
    {
        if (!EditorTheme::get().usesDarkControls())
        {
            return CDRF_DODEFAULT;
        }

        if (draw.nmcd.dwDrawStage == CDDS_PREPAINT)
        {
            return CDRF_NOTIFYITEMDRAW;
        }

        const HWND list = draw.nmcd.hdr.hwndFrom;
        const auto item = static_cast<int>(draw.nmcd.dwItemSpec);
        const COLORREF ground = GetFocus() == list ? DARK_PICKED : DARK_PICKED_IDLE;

        if (draw.nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT)
        {
            drawPictureOn(draw.nmcd.hdc, list, item, ground);
            return CDRF_DODEFAULT;
        }

        // The state the drawing comes with says every line is picked in a list that always shows them.
        if (draw.nmcd.dwDrawStage != CDDS_ITEMPREPAINT ||
            (ListView_GetItemState(list, item, LVIS_SELECTED) & LVIS_SELECTED) == 0)
        {
            return CDRF_DODEFAULT;
        }

        RECT line;

        // Between the columns' texts too. Not in its indent, which the system doesn't draw again as the keys leave the list.
        if (ListView_GetItemRect(list, item, &line, LVIR_BOUNDS))
        {
            line.left += indentOf(list, item);
            fillRect(draw.nmcd.hdc, line, ground);
        }

        draw.clrText = EditorTheme::get().colors().text;
        draw.clrTextBk = ground;
        draw.nmcd.uItemState &= ~static_cast<UINT>(CDIS_SELECTED | CDIS_FOCUS);
        return CDRF_NEWFONT | CDRF_NOTIFYPOSTPAINT;
    }

    /// <summary>The dialog boxes and, with <paramref name="isMessageBox"/>, the system's message boxes.</summary>
    LRESULT CALLBACK dialogProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                                DWORD_PTR isMessageBox)
    {
        const ThemeColors& colors = EditorTheme::get().colors();
        const auto dc = reinterpret_cast<HDC>(wParam);
        const auto control = reinterpret_cast<HWND>(lParam);

        if (answerDropDown(message, lParam))
        {
            return TRUE;
        }

        switch (message)
        {
            case WM_CTLCOLORDLG:
            case WM_CTLCOLORBTN:
                return colorControl(dc, colors.text, colors.bar);

            case WM_CTLCOLORSTATIC:
            {
                COLORREF ground = isMessageBox != 0 ? colors.pane : colors.bar;

                // An edit box that can't be typed in asks as a static.
                if (isClass(control, EDIT_CLASS))
                {
                    ground = colors.field;
                }

                return colorControl(dc, IsWindowEnabled(control) ? colors.text : colors.disabledText, ground);
            }

            case WM_CTLCOLOREDIT:
            case WM_CTLCOLORLISTBOX:
                return colorControl(dc, colors.text, colors.field);

            case WM_NOTIFY:
            {
                const auto& header = *reinterpret_cast<const NMHDR*>(lParam);

                if (header.code == NM_CUSTOMDRAW && isClass(header.hwndFrom, SLIDER_CLASS))
                {
                    return drawSlider(*reinterpret_cast<const NMCUSTOMDRAW*>(lParam));
                }

                if (header.code == NM_CUSTOMDRAW && isClass(header.hwndFrom, LIST_VIEW_CLASS))
                {
                    return drawListView(*reinterpret_cast<NMLVCUSTOMDRAW*>(lParam));
                }

                break;
            }

            case WM_PAINT:
            {
                if (isMessageBox != 0)
                {
                    paintMessageBox(window);
                    return 0;
                }

                break;
            }

            case WM_NCDESTROY:
            {
                RemoveWindowSubclass(window, &dialogProc, SUBCLASS_ID);
                break;
            }

            default:
                break;
        }

        return DefSubclassProc(window, message, wParam, lParam);
    }

    /// <summary>The window is a dialog box the theme has taken.</summary>
    bool isThemedDialog(HWND window)
    {
        DWORD_PTR data = 0;
        return GetWindowSubclass(window, &dialogProc, SUBCLASS_ID, &data) != FALSE;
    }

    /// <summary>The window is in a dialog box the theme has taken.</summary>
    bool isInThemedDialog(HWND window)
    {
        while ((GetWindowLongA(window, GWL_STYLE) & WS_CHILD) != 0)
        {
            window = GetParent(window);

            if (window == nullptr)
            {
                return false;
            }

            if (isThemedDialog(window))
            {
                return true;
            }
        }

        return false;
    }

    /// <summary>Gives a list the theme's colours, which it keeps.</summary>
    void colorListView(HWND list)
    {
        const ThemeColors& colors = EditorTheme::get().colors();
        ListView_SetBkColor(list, colors.field);
        ListView_SetTextBkColor(list, colors.field);
        ListView_SetTextColor(list, colors.text);
    }

    void themeButton(HWND button)
    {
        const LONG style = GetWindowLongA(button, GWL_STYLE);

        // The theme's buttons have no sunken edge around them.
        if (const LONG exStyle = GetWindowLongA(button, GWL_EXSTYLE);
            (exStyle & (WS_EX_CLIENTEDGE | WS_EX_STATICEDGE)) != 0)
        {
            SetWindowLongA(button, GWL_EXSTYLE, exStyle & ~(WS_EX_CLIENTEDGE | WS_EX_STATICEDGE));
            remeasure(button);
        }

        switch (style & BS_TYPEMASK)
        {
            case BS_PUSHBUTTON:
            case BS_DEFPUSHBUTTON:
            {
                SetWindowSubclass(button, &pushButtonProc, SUBCLASS_ID, 0);
                break;
            }

            case BS_CHECKBOX:
            case BS_AUTOCHECKBOX:
            case BS_RADIOBUTTON:
            case BS_AUTORADIOBUTTON:
            {
                SetWindowSubclass(button, &choiceProc, SUBCLASS_ID, 0);
                break;
            }

            case BS_GROUPBOX:
            {
                SetWindowSubclass(button, &groupProc, SUBCLASS_ID, 0);
                break;
            }

            default:
                break;
        }
    }

    void themeStatic(HWND control)
    {
        const LONG type = GetWindowLongA(control, GWL_STYLE) & SS_TYPEMASK;

        if (type == SS_ETCHEDHORZ || type == SS_GRAYFRAME)
        {
            SetWindowLongA(control, GWL_EXSTYLE, GetWindowLongA(control, GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
            remeasure(control);
            SetWindowSubclass(control, &lineProc, SUBCLASS_ID, 0);
        }
        else if (isPickedField(control))
        {
            SetWindowLongA(control, GWL_EXSTYLE, GetWindowLongA(control, GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
            remeasure(control);
            SetWindowSubclass(control, &pickedFieldProc, SUBCLASS_ID, 0);
        }
        else if (isLabel(control))
        {
            SetWindowSubclass(control, &labelProc, SUBCLASS_ID, 0);
        }
    }

    /// <summary>Themes one control. Again, it only takes the new colours.</summary>
    void themeControl(HWND control)
    {
        const EditorTheme& theme = EditorTheme::get();

        if (isClass(control, BUTTON_CLASS))
        {
            themeButton(control);
        }
        else if (isClass(control, STATIC_CLASS))
        {
            themeStatic(control);
        }
        else if (isClass(control, DROP_DOWN_CLASS))
        {
            // One that can be typed in keeps its own look.
            if ((GetWindowLongA(control, GWL_STYLE) & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST)
            {
                themeDropDown(control, 0);
            }
        }
        else if (isClass(control, LIST_TITLES_CLASS))
        {
            SetWindowSubclass(control, &listTitlesProc, SUBCLASS_ID, 0);
        }
        else if (isClass(control, EDIT_CLASS) || isClass(control, LIST_CLASS) || isClass(control, LIST_VIEW_CLASS))
        {
            theme.themeScrollBars(control);
            SetWindowSubclass(control, &fieldProc, SUBCLASS_ID, 0);
            clearMargins(control);
            remeasure(control);

            if (isClass(control, LIST_VIEW_CLASS))
            {
                colorListView(control);
            }
        }
    }

    BOOL CALLBACK themeChild(HWND child, [[maybe_unused]] LPARAM lParam)
    {
        if (isClass(child, DIALOG_CLASS))
        {
            SetWindowSubclass(child, &dialogProc, SUBCLASS_ID, FALSE);
        }
        else
        {
            themeControl(child);
        }

        return TRUE;
    }

    void themeDialog(HWND dialog, bool isMessageBox)
    {
        SetWindowSubclass(dialog, &dialogProc, SUBCLASS_ID, isMessageBox ? TRUE : FALSE);
        EnumChildWindows(dialog, &themeChild, 0);

        if ((GetWindowLongA(dialog, GWL_STYLE) & WS_CHILD) == 0)
        {
            EditorTheme::get().themeTitleBar(dialog);
        }
    }

    /// <summary>Keeps a dialog box at least as large as it opened, <paramref name="leastSize"/>.</summary>
    LRESULT CALLBACK leastSizeProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                   [[maybe_unused]] UINT_PTR id, DWORD_PTR leastSize)
    {
        if (message == WM_NCDESTROY)
        {
            RemoveWindowSubclass(window, &leastSizeProc, SUBCLASS_ID);
        }

        const LRESULT result = DefSubclassProc(window, message, wParam, lParam);

        if (message == WM_GETMINMAXINFO)
        {
            const auto size = static_cast<DWORD>(leastSize);
            reinterpret_cast<MINMAXINFO*>(lParam)->ptMinTrackSize = {LOWORD(size), HIWORD(size)};
        }

        return result;
    }

    /// <summary>A box that can be resized can't be made smaller than it opened: its controls would be cut off.</summary>
    void keepLeastSize(HWND dialog)
    {
        const LONG style = GetWindowLongA(dialog, GWL_STYLE);
        RECT rect;

        if ((style & WS_THICKFRAME) != 0 && (style & WS_CHILD) == 0 && GetWindowRect(dialog, &rect))
        {
            SetWindowSubclass(dialog, &leastSizeProc, SUBCLASS_ID,
                              static_cast<DWORD_PTR>(MAKELONG(rect.right - rect.left, rect.bottom - rect.top)));
        }
    }

    /// <summary>A dialog box has been set up: it is themed when it is the editor's own or a message box.</summary>
    void onDialogReady(HWND dialog)
    {
        const CWnd* window = CWnd::FromHandlePermanent(dialog);
        const bool isOwn =
            dynamic_cast<const CDialog*>(window) != nullptr && dynamic_cast<const CCommonDialog*>(window) == nullptr;

        if (isOwn || isInThemedDialog(dialog))
        {
            themeDialog(dialog, false);
            keepLeastSize(dialog);
        }
        else if (window == nullptr && GetDlgItem(dialog, MESSAGE_TEXT_ID) != nullptr &&
                 FindWindowExA(dialog, nullptr, DIRECT_UI_CLASS, nullptr) == nullptr)
        {
            themeDialog(dialog, true);
        }
    }

    LRESULT CALLBACK onMessageDone(int code, WPARAM wParam, LPARAM lParam)
    {
        if (code == HC_ACTION)
        {
            const auto& done = *reinterpret_cast<const CWPRETSTRUCT*>(lParam);

            if (done.message == WM_INITDIALOG && isClass(done.hwnd, DIALOG_CLASS))
            {
                onDialogReady(done.hwnd);
            }
            else if (done.message == WM_CREATE && isInThemedDialog(done.hwnd))
            {
                themeControl(done.hwnd);
            }
        }

        return CallNextHookEx(hook, code, wParam, lParam);
    }

    BOOL CALLBACK findOpenDialog(HWND window, LPARAM found)
    {
        if (!IsWindowVisible(window) || !isClass(window, DIALOG_CLASS))
        {
            return TRUE;
        }

        *reinterpret_cast<bool*>(found) = true;
        return FALSE;
    }

    BOOL CALLBACK refreshDialog(HWND window, [[maybe_unused]] LPARAM lParam)
    {
        if (isThemedDialog(window))
        {
            themeDialog(window, false);
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
        }

        return TRUE;
    }
}

void themeDropDown(HWND list, int height)
{
    COMBOBOXINFO info = {sizeof(COMBOBOXINFO)};

    if (GetComboBoxInfo(list, &info))
    {
        EditorTheme::get().themeScrollBars(info.hwndList);
        SetWindowSubclass(info.hwndList, &openListProc, SUBCLASS_ID, 0);
    }

    SetWindowSubclass(list, &dropDownProc, SUBCLASS_ID, static_cast<DWORD_PTR>(height));
    sizeDropDown(list, height);
}

bool answerDropDown(UINT message, LPARAM lParam)
{
    if (message == WM_MEASUREITEM)
    {
        auto& line = *reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);

        if (line.CtlType == ODT_COMBOBOX)
        {
            line.itemHeight = static_cast<UINT>(scaled(LIST_LINE_HEIGHT));
            return true;
        }
    }
    else if (message == WM_DRAWITEM)
    {
        const auto& line = *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);

        if (line.CtlType == ODT_COMBOBOX)
        {
            drawListLine(line);
            return true;
        }
    }

    return false;
}

void drawPickedField(HWND window, HDC dc, const RECT& box, const CString& text)
{
    const ThemeColors& colors = EditorTheme::get().colors();
    fillRounded(dc, box, scaled(CORNER_RADIUS), colors.field, colors.edge);
    const auto font = reinterpret_cast<HFONT>(SendMessageA(window, WM_GETFONT, 0, 0));
    const HGDIOBJ oldFont =
        SelectObject(dc, font != nullptr ? static_cast<HGDIOBJ>(font) : GetStockObject(DEFAULT_GUI_FONT));
    RECT line = box;
    InflateRect(&line, -scaled(FIELD_PADDING), 0);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, IsWindowEnabled(window) ? colors.text : colors.disabledText);
    DrawTextA(dc, text, -1, &line, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, oldFont);
}

void startDialogTheme()
{
    hook = SetWindowsHookExA(WH_CALLWNDPROCRET, &onMessageDone, nullptr, GetCurrentThreadId());

    if (hook == nullptr)
    {
        TRACE("The dialog boxes keep the system's look: SetWindowsHookEx gave %lu\n", GetLastError());
    }
}

void stopDialogTheme()
{
    if (hook != nullptr)
    {
        UnhookWindowsHookEx(hook);
        hook = nullptr;
    }
}

void refreshDialogTheme()
{
    EnumThreadWindows(GetCurrentThreadId(), &refreshDialog, 0);
}

bool isKeyForOpenDropDown(const MSG& message, HWND frame)
{
    if (message.message < WM_KEYFIRST || message.message > WM_KEYLAST || GetAncestor(message.hwnd, GA_ROOT) != frame)
    {
        return false;
    }

    char name[CLASS_NAME_SIZE] = {};
    GetClassNameA(message.hwnd, name, static_cast<int>(std::size(name)));
    return lstrcmpiA(name, DROP_DOWN_CLASS) == 0 && SendMessageA(message.hwnd, CB_GETDROPPEDSTATE, 0, 0) != 0;
}

int showMessageBox(LPCSTR text, LPCSTR caption, UINT style)
{
    if (areEditorMessagesCollected())
    {
        return collectEditorMessage(text, caption, style);
    }

    // None before the editor's window is made.
    const CWnd* owner = CWnd::GetSafeOwner();
    return MessageBoxA(owner != nullptr ? owner->m_hWnd : nullptr, text, caption, style);
}

bool isDialogOpen()
{
    bool found = false;
    EnumThreadWindows(GetCurrentThreadId(), &findOpenDialog, reinterpret_cast<LPARAM>(&found));
    return found;
}
