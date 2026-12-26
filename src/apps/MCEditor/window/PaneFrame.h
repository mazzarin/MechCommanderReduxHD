#pragma once

#include "window/PaneLayout.h"
#include "window/WindowSdl.h"

#include "platform/MCSdlHandle.h"

#include <RmlUi/Core/ElementDocument.h>

#include <memory>

// Port-only (Redux HD): the panes round the map in the editor's window on the systems without MFC, placed by PaneLayout:
// an edge is dragged for their sizes, a pane's caption to move it, with a mark where it goes. The class "hidden" closes one.

class PaneFrame
{
public:
    /// <summary>The panes in <paramref name="document"/>, which outlives it, at <paramref name="layout"/>.</summary>
    PaneFrame(Rml::ElementDocument& document, PaneLayout layout);

    const PaneLayout& layout() const { return _layout; }
    /// <summary>To call before each drawing, the document laid out: puts everything in its place.</summary>
    /// <returns>Whether something moved, so the document is to be laid out again.</returns>
    bool update();

    // The left button, at the window's pixels.

    /// <summary>A press on <paramref name="hovered"/>, null for nothing.</summary>
    /// <returns>Whether it holds an edge or a caption.</returns>
    bool press(const Rml::Element* hovered, SDL_FPoint pointer);
    bool isHeld() const { return _held.has_value(); }
    void drag(SDL_FPoint pointer);
    /// <summary>Lets go: a pane goes where the mark is.</summary>
    void release();
    /// <summary>Lets go, with everything as it was.</summary>
    void giveUp();
    /// <summary>Shows the pointer for what's under it: an edge's says which way it goes.</summary>
    void showPointer(const Rml::Element* hovered);

private:
    /// <summary>What's held: an edge or, by its caption, a pane; from where, and the places before it.</summary>
    struct Held
    {
        std::optional<PaneLayout::Divider> divider;
        std::string pane;
        SDL_FPoint start = {};
        PaneLayout before;
        /// <summary>Whether a caption's pointer has gone far enough to move the pane.</summary>
        bool isMoving = false;
    };

    Rml::Element& find(const std::string& id) const { return *_document.GetElementById(id); }
    float scale() const;
    PaneLayout::Room room() const;
    /// <summary>The edge <paramref name="element"/> is; none for another element.</summary>
    std::optional<PaneLayout::Divider> dividerOf(const Rml::Element* element) const;
    /// <summary>Shows where the pane held goes, for the pointer at a point of the room.</summary>
    void mark(const PaneLayout::Room& room, SDL_FPoint point);
    void letGo();

    Rml::ElementDocument& _document;
    PaneLayout _layout;
    std::optional<PaneLayout::Placed> _shown;
    std::optional<Held> _held;
    /// <summary>The places once the pane held is let go; none where it stays.</summary>
    std::optional<PaneLayout> _next;
    MCSdlHandle<SDL_Cursor> _acrossPointer;
    MCSdlHandle<SDL_Cursor> _downPointer;
    /// <summary>The pointer shown; null for the usual one.</summary>
    SDL_Cursor* _pointer = nullptr;
};
