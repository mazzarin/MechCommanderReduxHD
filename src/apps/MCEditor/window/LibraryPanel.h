#pragma once

#include "MapFeaturesModel.h"
#include "MarkedMatch.h"
#include "window/ScrollArea.h"

// Port-only (Redux HD): Map Features in the editor's window on the systems without MFC: the ground's and the objects'
// library, its search, its pages and their pictures (MapFeaturesModel, in the pane "features" of editor.rml).

class LibraryPanel
{
public:
    /// <summary>Shows <paramref name="model"/> in <paramref name="document"/>; both outlive it.</summary>
    LibraryPanel(MapFeaturesModel& model, Rml::ElementDocument& document);

    /// <summary>Takes an event of the pane.</summary>
    /// <returns>Whether it was one.</returns>
    bool act(const UiAct& act);
    /// <summary>Empties the search, as Escape does: another map's things may be others.</summary>
    void endSearch();
    /// <summary>To call before each drawing: asks the map what can be picked, and shows what changed.</summary>
    void update();
    /// <summary>The pane's picture <paramref name="name"/> ("piece:" and its number); none for another's.</summary>
    std::optional<WindowUi::Picture> picture(std::string_view name) const;
    /// <summary>Edit > Search Map Features: the search takes the keys.</summary>
    void startSearch();
    /// <summary>Whether what is typed goes to the search.</summary>
    bool isFocused() const;
    /// <summary>
    /// Takes a key of the search: the arrows and Page Up and Page Down mark a match, Enter picks it (the first without a
    /// mark), Escape empties the search, and Tab goes back to the map.
    /// </summary>
    bool key(SDL_Keycode key);
    /// <summary>The place of the piece named <paramref name="name"/> among those shown; none when none is.</summary>
    std::optional<size_t> indexOf(std::string_view name) const;
    /// <summary>Its element, scrolled into view.</summary>
    Rml::Element* elementOf(size_t index);

private:
    /// <summary>A thing in the grid: a heading over the search's matches, or a piece.</summary>
    struct Cell
    {
        std::optional<size_t> piece;
        std::string heading;
    };

    const std::vector<MapFeaturesModel::Tile>& shown() const;
    void leaveSearch() const;
    /// <summary>Marks the match a row under the marked one, or over it, and so on for <paramref name="rows"/>.</summary>
    void markRows(bool isDown, int32_t rows);
    /// <summary>The rows of matches that the grid has room for.</summary>
    int32_t rowsInView() const;
    /// <summary>Shows the match marked; the top without one.</summary>
    void showMarked();
    void pickMarked();
    void showPages();
    void showKinds();
    void showChoices();
    void layOut();
    /// <summary>Asks the map again which pieces can be picked and which one is: the page's, and the matches in view.</summary>
    void askStates();
    void addRow(std::vector<ScrollPlace>& places, size_t first, size_t last, float& top);
    ScrollThing thingOf(size_t cell);
    /// <summary>The number a picture has in the documents: the same for as long as it's shown.</summary>
    uint64_t numberOf(const std::shared_ptr<Thumbnail>& picture);
    void forgetOldPictures();
    Rml::Element& find(const char* id) const;

    MapFeaturesModel& _model;
    Rml::ElementDocument& _document;
    ScrollArea _grid;
    std::vector<Cell> _cells;
    /// <summary>Each piece's place in the grid.</summary>
    std::vector<size_t> _pieceCells;
    /// <summary>The match the arrows marked, which Enter picks.</summary>
    MarkedMatch _marked;
    std::unordered_map<uint64_t, std::shared_ptr<Thumbnail>> _pictures;
    std::unordered_map<const Thumbnail*, uint64_t> _numbers;
    uint64_t _lastNumber = 0;
    uint64_t _shownVersion = 0;
    float _shownWidth = 0.0f;
    /// <summary>The pieces the grid was laid out for (MapFeaturesModel::listing).</summary>
    uint64_t _shownListing = 0;
};
