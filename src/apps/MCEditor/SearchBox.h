#pragma once

struct ThemeColors;

/// <summary>What a <see cref="SearchBox"/> tells of what's typed in it.</summary>
class SearchBoxOwner
{
public:
    /// <summary>The text changed, typed or cleared.</summary>
    virtual void searchChanged() = 0;
    /// <summary>Key <paramref name="key"/> was pressed in the box, with Shift or not.</summary>
    /// <returns>Whether the owner took it; the text takes the others.</returns>
    virtual bool searchKey(UINT key, bool shift) = 0;

protected:
    ~SearchBoxOwner() = default;
};

/// <summary>
/// A box to search in: a magnifier, the text, and maybe a cross that clears it once there is some. The keys typed in it are
/// its own, not the frame's shortcuts, but for those with Ctrl or Alt and the function keys. What a text field takes of
/// those stays its own too, and the keys of Undo and Redo.
/// </summary>
/// <remarks>Port-only (Redux HD).</remarks>
class SearchBox : public CWnd
{
public:
    /// <summary>The box's height, in pixels at the standard scale.</summary>
    static constexpr int HEIGHT = 28;

    /// <summary>
    /// Makes the box in <paramref name="parent"/>, on ground of the theme's colour <paramref name="ground"/>, for
    /// <paramref name="owner"/>. It shows string <paramref name="hint"/> while it is empty, and has the cross that clears
    /// it if <paramref name="clears"/>.
    /// </summary>
    BOOL create(CWnd& parent, UINT id, UINT hint, COLORREF ThemeColors::* ground, SearchBoxOwner& owner, bool clears);
    CString text() const;
    /// <summary>Empties the box.</summary>
    void clear();
    /// <summary>Gives the box the keys, its text selected.</summary>
    void focus();
    /// <summary>The box has the keys.</summary>
    bool isFocused() const { return ::GetFocus() == _edit.m_hWnd; }
    /// <summary>The theme's colours changed.</summary>
    void themeChanged();

    /// <summary>Keeps the box's own keys from the frame's shortcuts.</summary>
    BOOL PreTranslateMessage(MSG* pMsg) override;

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC* pDC);
    afx_msg void OnSize(UINT nType, int cx, int cy);
    /// <summary>Gives the text the theme's colours.</summary>
    afx_msg HBRUSH OnCtlColor(CDC* pDC, CWnd* pWnd, UINT nCtlColor);
    /// <summary>Handle the mouse: a click on the cross clears the box, anywhere else gives it the keys.</summary>
    afx_msg void OnLButtonDown(UINT nFlags, CPoint point);
    afx_msg void OnMouseMove(UINT nFlags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg BOOL OnSetCursor(CWnd* pWnd, UINT nHitTest, UINT message);
    /// <summary>Handle the text's own messages: it changed, or the keys came or went.</summary>
    afx_msg void OnTextChanged();
    afx_msg void OnFocusChanged();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>The text field, with the hint drawn over it while it's empty.</summary>
    class Field : public CEdit
    {
    public:
        CString hint;

    protected:
        afx_msg void OnPaint();
        DECLARE_MESSAGE_MAP()
    };

    /// <summary>Where the cross is, once there is text; no width in a box without one.</summary>
    CRect clearRect() const;
    /// <summary>Whether <paramref name="point"/> is on the cross, and it shows.</summary>
    bool isOnClear(CPoint point) const;

    SearchBoxOwner* _owner = nullptr;
    /// <summary>The colour the box lies on.</summary>
    COLORREF ThemeColors::* _ground = nullptr;
    Field _edit;
    /// <summary>The ground of the text, in the theme's colour.</summary>
    CBrush _field;
    /// <summary>The box has the cross, and the cursor is over it.</summary>
    bool _clears = false;
    bool _clearHot = false;
    /// <summary>There is no text: the hint shows, the cross doesn't.</summary>
    bool _empty = true;
};
