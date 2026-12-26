#pragma once

#include "FindModel.h"
#include "SearchBox.h"

#include <array>
#include <optional>

class DreditorView;

/// <summary>
/// Find on the map: a bar over the map's top right corner with the text to look for, which of the pieces found is shown,
/// arrows to the previous and the next, and a cross that closes it. The pieces found are marked while it's open.
/// </summary>
/// <remarks>
/// Port-only (Redux HD). Enter and Shift+Enter in the box are the arrows too, and Escape the cross. It lies on the view it
/// is opened over, which tells it of its size (<see cref="place"/>) and has it draw the marks (<see cref="drawMarks"/>).
/// </remarks>
class FindBar
    : public CWnd
    , private SearchBoxOwner
{
public:
    /// <summary>
    /// Opens the bar over <paramref name="view"/> with the text it had, selected; one that is open there only gets the
    /// keys.
    /// </summary>
    /// <returns>Whether it could be made.</returns>
    bool open(DreditorView& view);
    /// <summary>Closes the bar if it's open, and its marks go.</summary>
    void close();
    /// <summary>Puts the bar in its corner of the view.</summary>
    void place();
    /// <summary>
    /// Marks the pieces found in <paramref name="dc"/>, <paramref name="size"/> large, whose top-left corner shows view
    /// position <paramref name="origin"/>, at zoom level <paramref name="zoom"/>.
    /// </summary>
    void drawMarks(const POINT& origin, HDC dc, const SIZE& size, int32_t zoom) const;
    /// <summary>
    /// Adds to <paramref name="state"/> what <see cref="drawMarks"/> would mark now. It looks again first if the map changed.
    /// </summary>
    void addMarks(DrawnState& state);
    /// <summary>The theme's colours changed.</summary>
    void themeChanged();

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    /// <summary>Handle the mouse: a click on a button does what it's for; the one under the cursor is lit.</summary>
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    /// <summary>Shows the cursor, which the view under the bar hides.</summary>
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);

    /// <summary>The tool tips of the buttons, with their keys.</summary>
    INT_PTR OnToolHitTest(CPoint point, TOOLINFO* pTI) const override;

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>The buttons, from the left.</summary>
    enum Button : size_t
    {
        PREVIOUS,
        NEXT,
        CLOSE,
        BUTTON_COUNT,
    };

    bool isOpen() const { return m_hWnd != nullptr && _view != nullptr; }
    /// <summary>Handles the box: finds what's typed and shows the piece nearest the middle of the view.</summary>
    void searchChanged() override;
    /// <summary>Handles the box's keys: Enter, the arrows up and down, Escape, and Tab, which goes back to the map.</summary>
    bool searchKey(UINT key, bool shift) override;
    /// <summary>Does what button <paramref name="button"/> is for.</summary>
    void press(Button button);
    /// <summary>Shows the piece <paramref name="delta"/> places on.</summary>
    void step(int32_t delta);
    /// <summary>Draws the view and the bar again.</summary>
    void redraw();
    /// <summary>Works out the bar's size and where everything is in it.</summary>
    CSize layOut();
    /// <summary>The button under <paramref name="point"/>, if any.</summary>
    std::optional<Button> buttonAt(CPoint point) const;

    /// <summary>The view the bar is open over; null while it's closed.</summary>
    DreditorView* _view = nullptr;
    FindModel _find;
    SearchBox _box;
    CRect _count = CRect(0, 0, 0, 0);
    std::array<CRect, BUTTON_COUNT> _buttons;
    std::optional<Button> _hot;
};
