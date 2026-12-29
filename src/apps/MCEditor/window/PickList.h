#pragma once

#include "window/ScrollArea.h"

#include <span>

struct UiAct;

// Port-only (Redux HD): a box's list of lines in columns, as SearchList is Windows': one pick or many, by the pointer and
// the arrows, and only the lines a search finds (network/MCNameSearch.h).

class PickList
{
public:
    /// <summary>A column: its title's text, and its share of the width.</summary>
    struct Column
    {
        UINT title = 0;
        int32_t share = 1;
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
        /// <summary>Whether the check box before it is ticked; none for a line without one.</summary>
        std::optional<bool> tick;
        /// <summary>
        /// The sign before it, whose room a plain one has too; none for a line of a list without signs.
        /// </summary>
        std::optional<FindingTone> sign;
        /// <summary>Whether it's the heading of the lines after it.</summary>
        bool isHeading = false;
    };

    /// <summary>
    /// Makes the list in <paramref name="element"/>, a "table" of look.rcss, whose id its events are known by. A list with
    /// no titles has no headings. Several lines can be picked, with Shift and Control (Command on the Mac), where it
    /// <paramref name="picksMany"/>.
    /// </summary>
    void attach(Rml::Element& element, std::span<const Column> columns, bool picksMany = false);
    /// <summary>Has the list say <paramref name="text"/>, quietly, while it has no lines.</summary>
    void setEmptyText(const CString& text);
    /// <summary>Lists <paramref name="lines"/>, or those the search finds; what was picked stays so where it's there.</summary>
    void setLines(std::vector<Line> lines);
    /// <summary>Lists what <paramref name="typed"/> finds, all when it's empty, and picks the first it found.</summary>
    void search(const std::string& typed);
    /// <summary>Gives the line <paramref name="key"/> other texts, or another tick, wherever it is.</summary>
    void setTexts(size_t key, std::vector<CString> texts);
    void setTick(size_t key, bool isTicked);

    /// <summary>The key of the first line picked; none without one.</summary>
    std::optional<size_t> picked() const;
    /// <summary>The keys of the lines picked, in the list's order.</summary>
    std::vector<size_t> allPicked() const;
    /// <summary>Picks the line <paramref name="key"/> alone and shows it.</summary>
    void pick(size_t key);
    void pickNone();
    /// <summary>Picks the last line when none is: for a list whose last was taken from it.</summary>
    void pickLastIfNone();

    /// <summary>Takes a press on a line.</summary>
    /// <returns>Whether other lines are picked now.</returns>
    bool act(const UiAct& act);
    /// <summary>Whether <paramref name="act"/> is a double click on a line, which the press before it picked.</summary>
    bool isDoubleClick(const UiAct& act) const;
    /// <summary>The line whose check box <paramref name="act"/> is a press on; none for anything else.</summary>
    std::optional<size_t> tickOf(const UiAct& act) const;
    /// <summary>Takes the Up and Down keys. The box asks it while the list or its search has the keys.</summary>
    /// <returns>Whether it was one of them.</returns>
    bool key(SDL_Keycode key);
    bool hasKeys() const;
    void takeKeys();
    /// <summary>To call before each drawing.</summary>
    void update();

private:
    /// <summary>The line at place <paramref name="at"/> of those shown.</summary>
    const Line& shownLine(size_t at) const { return _lines[_shown[at]]; }
    ScrollThing thingOf(size_t at) const;
    std::string cellOf(size_t column, const std::string& rml) const;
    bool isPicked(size_t key) const { return std::ranges::contains(_picks, key); }
    /// <summary>The lines the search finds, by their places; all when nothing is typed.</summary>
    std::vector<size_t> found() const;
    bool isSearching() const;
    /// <summary>Lists the lines <paramref name="shown"/>, and picks those of <paramref name="picks"/>.</summary>
    void list(std::vector<size_t> shown, const std::vector<size_t>& picks);
    /// <summary>Picks the line at <paramref name="at"/> with what is held, as a system's list does.</summary>
    /// <returns>Whether other lines are picked now.</returns>
    bool pickAt(size_t at, bool isAdded, bool isRange);
    /// <summary>The place of <paramref name="key"/> among those shown.</summary>
    std::optional<size_t> placeOf(size_t key) const;

    Rml::Element* _list = nullptr;
    Rml::Element* _heads = nullptr;
    Rml::Element* _empty = nullptr;
    std::string _act;
    std::vector<int32_t> _shares;
    bool _picksMany = false;
    ScrollArea _area;
    std::vector<Line> _lines;
    std::string _typed;
    /// <summary>The lines listed, by their places in <see cref="_lines"/>, and the keys of those picked.</summary>
    std::vector<size_t> _shown;
    std::vector<size_t> _picks;
    /// <summary>The line the arrows go on from, and the one a range starts at: their keys.</summary>
    std::optional<size_t> _last;
    std::optional<size_t> _first;
    /// <summary>The place to scroll to once the lines are laid out.</summary>
    std::optional<size_t> _toShow;
    float _headsWidth = 0.0f;
};
