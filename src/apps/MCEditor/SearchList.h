#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "lib/MCOptionalRef.h"

/// <summary>
/// Port-only (Redux HD): a dialog box's list of lines in columns that share its width, with the field over it, where it
/// has one, that searches it (network/MCNameSearch.h).
/// </summary>
class SearchList : public CListCtrl
{
public:
    /// <summary>A column: its title, 0 for a list without them, and its share of the width.</summary>
    struct Column
    {
        UINT title = 0;
        int share = 1;
    };

    /// <summary>A line of the list.</summary>
    struct Line
    {
        /// <summary>What it is to its box: its place among what the box lists.</summary>
        size_t key = 0;
        /// <summary>Its columns' texts, its name first.</summary>
        std::vector<CString> texts;
        /// <summary>What finds it besides its name.</summary>
        CString kind;
        int icon = I_IMAGENONE;
        /// <summary>How far in it stands, in icons: a line under a heading is one in.</summary>
        int indent = 0;
    };

    /// <summary>Makes its columns; <paramref name="search"/> is the field that searches it.</summary>
    void start(std::span<const Column> columns, MCOptionalRef<CWnd> search = std::nullopt);
    /// <summary>Has the list say <paramref name="text"/>, quietly, while it has no lines.</summary>
    void setEmptyText(const CString& text) { _emptyText = text; }
    /// <summary>Lists <paramref name="lines"/>, or those the search finds; what was picked stays so where it's there.</summary>
    void setLines(std::vector<Line> lines);
    /// <summary>Lists what the search finds, all when it's empty, and picks the first it found.</summary>
    void search();
    /// <summary>Gives the line <paramref name="key"/> other texts, wherever it is.</summary>
    void setTexts(size_t key, const std::vector<CString>& texts);

    /// <summary>The key of the line picked; none without one.</summary>
    std::optional<size_t> picked() const;
    std::vector<size_t> allPicked() const;
    /// <summary>Picks the line <paramref name="key"/> alone and shows it.</summary>
    void pick(size_t key);
    void pickNone();
    /// <summary>Picks the last line when none is: for a list whose last was taken from it.</summary>
    void pickLastIfNone();

    /// <summary>
    /// Takes <paramref name="message"/> when it's a key the list has while its search has the keys: the arrows. For the
    /// box's PreTranslateMessage.
    /// </summary>
    bool takesKey(const MSG& message);
    /// <summary>Whether <paramref name="message"/> is Enter, pressed in the list or its search.</summary>
    bool isEnter(const MSG& message) const;

    /// <summary>Whether a list's notice of a changed line says that it was picked, or is so no more.</summary>
    static bool isPickChanged(const NMHDR* notice);

protected:
    afx_msg void OnSize(UINT nType, int cx, int cy);
    /// <summary>Paints the list, and in an empty one its text.</summary>
    afx_msg void OnPaint();

    DECLARE_MESSAGE_MAP()

private:
    /// <summary>Lists the lines <paramref name="shown"/>, and picks those of <paramref name="picked"/>.</summary>
    void list(const std::vector<size_t>& shown, const std::vector<size_t>& picked);
    /// <summary>The lines the search finds, by their places; all when nothing is typed.</summary>
    std::vector<size_t> found() const;
    bool isSearching() const;
    /// <summary>Whether it has no lines, and says so.</summary>
    bool showsEmptyText() const;
    /// <summary>Whether its columns have titles over them.</summary>
    bool hasTitles() const;
    /// <summary>Whether it has more lines than it shows at once.</summary>
    bool needsScrollBar() const;
    /// <summary>
    /// Gives the columns their shares of the width, all of it or, <paramref name="besideScrollBar"/>, what the scroll bar
    /// leaves.
    /// </summary>
    void sizeColumns(bool besideScrollBar);

    std::vector<Line> _lines;
    std::vector<int> _shares;
    MCOptionalRef<CWnd> _search;
    CString _emptyText;
};
