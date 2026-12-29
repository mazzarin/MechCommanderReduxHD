#pragma once

#include "EditorText.h"

#include <cstdint>
#include <vector>

// The layout of the editor's dialog boxes (Redux HD), for what the program places in them itself. Their templates follow
// it too, which scripts/ci/dialog_layout.py checks. In dialog units, so that it grows with the font.

namespace DialogLayout
{
    /// <summary>A line of text, and a field, drop-down list or button.</summary>
    inline constexpr int TEXT_HEIGHT = 8;
    inline constexpr int FIELD_HEIGHT = 14;
    /// <summary>Between a caption and its field, a field and its button, and the rows of a group.</summary>
    inline constexpr int CLOSE_GAP = 4;
    /// <summary>Between two columns, and two rows that have captions.</summary>
    inline constexpr int APART_GAP = 8;
    /// <summary>The "..." button beside a field picked on the map.</summary>
    inline constexpr int PICK_BUTTON_WIDTH = 14;

#ifndef MC_EDITOR_PORTABLE
    /// <summary><paramref name="units"/> across in <paramref name="dialog"/>, in pixels.</summary>
    inline int across(const CWnd& dialog, int units)
    {
        RECT rect = {0, 0, units, 0};
        ::MapDialogRect(dialog.m_hWnd, &rect);
        return rect.right;
    }

    /// <summary><paramref name="units"/> down in <paramref name="dialog"/>, in pixels.</summary>
    inline int down(const CWnd& dialog, int units)
    {
        RECT rect = {0, 0, 0, units};
        ::MapDialogRect(dialog.m_hWnd, &rect);
        return rect.bottom;
    }

    /// <summary>
    /// Fills <paramref name="list"/> with <paramref name="lines"/> alone, line <paramref name="chosen"/> chosen; -1 for
    /// none.
    /// </summary>
    inline void fillList(CComboBox& list, const std::vector<CString>& lines, int32_t chosen)
    {
        list.ResetContent();

        for (const CString& line : lines)
        {
            list.AddString(line);
        }

        list.SetCurSel(chosen);
    }

    /// <summary>The number typed in <paramref name="control"/>, <paramref name="most"/> at most; 0 for none.</summary>
    inline int32_t numberIn(const CWnd& dialog, int control, int32_t most)
    {
        CString typed;
        dialog.GetDlgItemText(control, typed);
        return typedNumber(typed, most);
    }

    /// <summary>Shows <paramref name="number"/> in <paramref name="control"/>, nothing for 0.</summary>
    inline void showNumber(CWnd& dialog, int control, int32_t number)
    {
        dialog.SetDlgItemText(control, numberFieldText(number));
    }

    /// <summary>
    /// Marks the button Enter clicks in <paramref name="dialog"/>, which the system leaves unmarked once it was disabled.
    /// While another button has the keys, Enter clicks that one, which has the mark.
    /// </summary>
    inline void markDefaultButton(const CWnd& dialog)
    {
        const LRESULT found = ::SendMessage(dialog.m_hWnd, DM_GETDEFID, 0, 0);
        const HWND keys = ::GetFocus();
        const LRESULT kind = keys != nullptr ? ::SendMessage(keys, WM_GETDLGCODE, 0, 0) : 0;

        if (HIWORD(found) == DC_HASDEFID && (kind & (DLGC_DEFPUSHBUTTON | DLGC_UNDEFPUSHBUTTON)) == 0)
        {
            ::SendDlgItemMessage(dialog.m_hWnd, LOWORD(found), BM_SETSTYLE, BS_DEFPUSHBUTTON, TRUE);
        }
    }

    /// <summary>
    /// Enables the button <paramref name="id"/> of <paramref name="dialog"/>, or not: one that has the keys hands them to
    /// <paramref name="next"/> first, as a disabled one would keep them.
    /// </summary>
    inline void enableButton(const CWnd& dialog, int id, bool enabled, CWnd& next)
    {
        CWnd* button = dialog.GetDlgItem(id);

        if (!enabled && CWnd::GetFocus() == button)
        {
            // Not by SetFocus, which leaves the mark of the button Enter clicks on this one.
            ::SendMessage(dialog.m_hWnd, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(next.m_hWnd), TRUE);
        }

        button->EnableWindow(enabled ? TRUE : FALSE);
        markDefaultButton(dialog);
    }
#endif
}
