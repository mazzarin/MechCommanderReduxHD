#include "stdafx.h"
#include "DialogTheme.h"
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
    constexpr int SLIDER_GROOVE = 5;
    constexpr int GROUP_TEXT_LEFT = 9;
    constexpr int GROUP_TEXT_MARGIN = 3;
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
                         const ThemeColors& colors = EditorTheme::get().colors();
                         const LRESULT state = SendMessageA(button, BM_GETSTATE, 0, 0);
                         const bool enabled = IsWindowEnabled(button) != FALSE;
                         const bool isDefault = (GetWindowLongA(button, GWL_STYLE) & BS_TYPEMASK) == BS_DEFPUSHBUTTON;
                         COLORREF fill = colors.field;

                         if ((state & BST_PUSHED) != 0)
                         {
                             fill = colors.on;
                         }
                         else if (enabled && (state & BST_HOT) != 0)
                         {
                             fill = colors.hover;
                         }

                         const bool accented = isDefault && enabled;
                         fillRounded(dc, client, scaled(CORNER_RADIUS), fill, accented ? colors.accent : colors.edge,
                                     accented ? DEFAULT_EDGE : 1.0f);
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
                         const LRESULT state = SendMessageA(button, BM_GETSTATE, 0, 0);
                         const bool enabled = IsWindowEnabled(button) != FALSE;
                         const bool chosen = SendMessageA(button, BM_GETCHECK, 0, 0) == BST_CHECKED;
                         const bool hot = (state & BST_HOT) != 0;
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

    void paintDropDown(HWND list)
    {
        paintControl(list,
                     [list](HDC dc, const RECT& client)
                     {
                         const ThemeColors& colors = EditorTheme::get().colors();
                         const bool enabled = IsWindowEnabled(list) != FALSE;
                         POINT cursor;
                         const bool hot = enabled && GetCursorPos(&cursor) && WindowFromPoint(cursor) == list;
                         const bool open = SendMessageA(list, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
                         fillRounded(dc, client, scaled(CORNER_RADIUS), hot || open ? colors.hover : colors.field,
                                     GetFocus() == list ? colors.accent : colors.edge);
                         RECT chevron = client;
                         chevron.left = client.right - scaled(CHEVRON_WIDTH);
                         drawChevron(dc, chevron, enabled ? colors.dimText : colors.disabledText);
                         const LRESULT chosen = SendMessageA(list, CB_GETCURSEL, 0, 0);
                         const LRESULT length =
                             chosen != CB_ERR ? SendMessageA(list, CB_GETLBTEXTLEN, static_cast<WPARAM>(chosen), 0) : 0;

                         if (length <= 0)
                         {
                             return;
                         }

                         std::string label(static_cast<size_t>(length) + 1, '\0');
                         SendMessageA(list, CB_GETLBTEXT, static_cast<WPARAM>(chosen),
                                      reinterpret_cast<LPARAM>(label.data()));
                         RECT text = client;
                         text.left += scaled(FIELD_PADDING);
                         text.right = chevron.left;
                         SetTextColor(dc, enabled ? colors.text : colors.disabledText);
                         DrawTextA(dc, label.c_str(), -1, &text,
                                   DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                     });
    }

    LRESULT CALLBACK dropDownProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                                  [[maybe_unused]] DWORD_PTR data)
    {
        // The list it opens asks it for its colours.
        if (message == WM_CTLCOLORLISTBOX)
        {
            const ThemeColors& colors = EditorTheme::get().colors();
            return colorControl(reinterpret_cast<HDC>(wParam), colors.text, colors.pane);
        }

        return paintedProc(window, message, wParam, lParam, &dropDownProc, &paintDropDown);
    }

    /// <summary>Draws a group box: only its frame and its heading, as the controls in it are drawn on their own.</summary>
    void paintGroup(HWND group)
    {
        const ThemeColors& colors = EditorTheme::get().colors();
        PAINTSTRUCT paint;
        const HDC dc = BeginPaint(group, &paint);
        RECT frame;
        GetClientRect(group, &frame);
        const auto font = reinterpret_cast<HFONT>(SendMessageA(group, WM_GETFONT, 0, 0));
        const HGDIOBJ oldFont =
            SelectObject(dc, font != nullptr ? static_cast<HGDIOBJ>(font) : GetStockObject(DEFAULT_GUI_FONT));
        const CString heading = textOf(group);
        SIZE extent;
        GetTextExtentPoint32A(dc, "M", 1, &extent);
        frame.top += extent.cy / 2;
        const HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
        const HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        SetDCPenColor(dc, colors.edge);
        const int corner = scaled(CORNER_RADIUS) * 2;
        RoundRect(dc, frame.left, frame.top, frame.right, frame.bottom, corner, corner);
        SelectObject(dc, oldPen);
        SelectObject(dc, oldBrush);

        if (!heading.IsEmpty())
        {
            RECT text = {scaled(GROUP_TEXT_LEFT), 0, 0, 0};
            DrawTextA(dc, heading, -1, &text, DT_CALCRECT | DT_SINGLELINE);
            RECT ground = text;
            InflateRect(&ground, scaled(GROUP_TEXT_MARGIN), 0);
            fillRect(dc, ground, colors.bar);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, IsWindowEnabled(group) ? colors.dimText : colors.disabledText);
            DrawTextA(dc, heading, -1, &text, DT_SINGLELINE | prefixFlag(group));
        }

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

    /// <summary>Draws the border of a field over the system's: a line, the field's colour inside it.</summary>
    void drawBorder(HWND field)
    {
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
        SetDCBrushColor(dc, isClass(field, STATIC_CLASS) ? colors.bar : colors.field);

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

    /// <summary>The edit boxes, lists and boxed texts: their own painting, with the theme's border.</summary>
    LRESULT CALLBACK fieldProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                               [[maybe_unused]] DWORD_PTR data)
    {
        const LRESULT result = DefSubclassProc(window, message, wParam, lParam);

        switch (message)
        {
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

    /// <summary>The dialog boxes and, with <paramref name="isMessageBox"/>, the system's message boxes.</summary>
    LRESULT CALLBACK dialogProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, [[maybe_unused]] UINT_PTR id,
                                DWORD_PTR isMessageBox)
    {
        const ThemeColors& colors = EditorTheme::get().colors();
        const auto dc = reinterpret_cast<HDC>(wParam);
        const auto control = reinterpret_cast<HWND>(lParam);

        switch (message)
        {
            case WM_CTLCOLORDLG:
            case WM_CTLCOLORBTN:
                return colorControl(dc, colors.text, colors.bar);

            case WM_CTLCOLORSTATIC:
            {
                // An edit box that can't be typed in asks as a static.
                if (isClass(control, EDIT_CLASS))
                {
                    return colorControl(dc, colors.dimText, colors.field);
                }

                return colorControl(dc, IsWindowEnabled(control) ? colors.text : colors.disabledText,
                                    isMessageBox != 0 ? colors.pane : colors.bar);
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
            SetWindowPos(button, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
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
            SetWindowPos(control, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            SetWindowSubclass(control, &lineProc, SUBCLASS_ID, 0);
        }
        else
        {
            SetWindowSubclass(control, &fieldProc, SUBCLASS_ID, 0);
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
            COMBOBOXINFO info = {sizeof(COMBOBOXINFO)};

            if (GetComboBoxInfo(control, &info))
            {
                theme.themeScrollBars(info.hwndList);
            }

            // One that can be typed in keeps its own look.
            if ((GetWindowLongA(control, GWL_STYLE) & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST)
            {
                SetWindowSubclass(control, &dropDownProc, SUBCLASS_ID, 0);
            }
        }
        else if (isClass(control, EDIT_CLASS) || isClass(control, LIST_CLASS) || isClass(control, LIST_VIEW_CLASS))
        {
            theme.themeScrollBars(control);
            SetWindowSubclass(control, &fieldProc, SUBCLASS_ID, 0);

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

    /// <summary>A dialog box has been set up: it is themed when it is the editor's own or a message box.</summary>
    void onDialogReady(HWND dialog)
    {
        const CWnd* window = CWnd::FromHandlePermanent(dialog);
        const bool isOwn =
            dynamic_cast<const CDialog*>(window) != nullptr && dynamic_cast<const CCommonDialog*>(window) == nullptr;

        if (isOwn || isInThemedDialog(dialog))
        {
            themeDialog(dialog, false);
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
