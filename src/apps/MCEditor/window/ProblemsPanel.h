#pragma once

#include "network/MCMapProblems.h"
#include "window/ScrollArea.h"

#include <functional>
#include <optional>
#include <vector>

// Port-only (Redux HD): the Problems pane in the editor's window on the systems without MFC, as ProblemsPane has it: what is
// wrong with the map, a line each, with a circled cross for what stops a save and a triangle for a warning. A line picked
// selects the piece it's about and centres the map on it.

class ProblemsPanel
{
public:
    using Show = std::function<void(const MCMapPiece& piece)>;

    /// <summary>The pane in <paramref name="document"/>, which outlives it.</summary>
    ProblemsPanel(Rml::ElementDocument& document, Show show);

    /// <summary>
    /// Lists <paramref name="problems"/>; the line picked stays picked while its problem lasts. With none, the pane says
    /// <paramref name="emptyText"/>.
    /// </summary>
    void setProblems(std::vector<MCMapProblem> problems, const CString& emptyText);
    /// <summary>Gives the list the keys.</summary>
    void focus();
    bool isFocused() const;
    /// <summary>Takes an event of the pane.</summary>
    /// <returns>Whether it was one.</returns>
    bool act(const UiAct& act);
    /// <summary>Takes a key of the list: the arrows, Home and End, Enter, and Escape, which goes back to the map.</summary>
    bool key(SDL_Keycode key);
    /// <summary>To call before each drawing: shows what changed.</summary>
    void update() { _list.update(); }

private:
    ScrollThing lineOf(size_t line) const;
    void pick(size_t line);
    void showPicked() const;
    void leave() const;

    Rml::ElementDocument& _document;
    Show _show;
    ScrollArea _list;
    std::vector<MCMapProblem> _problems;
    std::optional<size_t> _picked;
};
