#include "stdafx.h"
#include "window/LibraryPanel.h"
#include "EditorText.h"
#include "Thumbnail.h"
#include "resource.h"
#include "window/WindowBox.h"
#include "window/WindowNumbers.h"

#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>

#include <format>
#include <ranges>
#include <span>

namespace
{
    // The layout, in points: as Windows' pane has it.
    constexpr float TILE_WIDTH = 66.0f;
    constexpr float TILE_BOX_HEIGHT = 58.0f;
    constexpr float NAME_HEIGHT = 18.0f;
    /// <summary>Each line more of a name.</summary>
    constexpr float NEXT_LINE = 14.0f;
    constexpr float TILE_GAP = 6.0f;
    constexpr float PICTURE_MARGIN = 3.0f;
    constexpr float HEADING_TOP = 12.0f;
    constexpr float HEADING_HEIGHT = 16.0f;
    constexpr float HEADING_BOTTOM = 7.0f;
    /// <summary>The largest a picture is shown, over its size at the standard scale.</summary>
    constexpr float LARGEST_PICTURE = 1.1f;

    constexpr std::string_view PIECE_PICTURE = "piece:";

    // The pane's elements and what they're for (editor.rml).
    constexpr char SEARCH[] = "library-search";
    constexpr char PAGES[] = "library-pages";
    constexpr char KINDS[] = "library-kinds";
    constexpr char CHOICES[] = "library-choices";
    constexpr char TILES[] = "library-tiles";
    constexpr char SEARCH_CLEAR[] = "library-clear";
    constexpr char SIDE_CHOICE[] = "library-side";
    constexpr char VARIANT_CHOICE[] = "library-variant";

    /// <summary>
    /// The lines that <paramref name="name"/> takes in <paramref name="widest"/> pixels in the letters of
    /// <paramref name="element"/>: it's cut between words alone, as RmlUi does.
    /// </summary>
    int32_t linesOf(const std::string& name, Rml::Element& element, float widest)
    {
        int32_t lines = 1;
        std::string line;

        for (const auto part : std::views::split(name, ' '))
        {
            const std::string word(part.begin(), part.end());
            const std::string longer = line.empty() ? word : line + ' ' + word;
            const bool isFull =
                !line.empty() && static_cast<float>(Rml::ElementUtilities::GetStringWidth(&element, longer)) > widest;
            lines += isFull ? 1 : 0;
            line = isFull ? word : longer;
        }

        return lines;
    }

    std::string choicesRml(const std::vector<MapFeaturesModel::Choice>& choices, int32_t chosen, bool isEnabled,
                           const char* act)
    {
        std::string rml = "<div class=\"choices\">";

        for (const MapFeaturesModel::Choice& choice : choices)
        {
            rml += std::format("<button class=\"radio{}{}\" act=\"{}\" value=\"{}\"><span class=\"mark\"><span "
                               "class=\"dot\"/></span><div>{}</div></button>",
                               choice.value == chosen ? " on" : "", isEnabled ? "" : " off", act, choice.value,
                               uiText(choice.label));
        }

        return rml + "</div>";
    }
}

LibraryPanel::LibraryPanel(MapFeaturesModel& model, Rml::ElementDocument& document) : _model(model), _document(document)
{
    _grid.attach(find(TILES), TILES, [this](size_t cell) { return thingOf(cell); });
}

Rml::Element& LibraryPanel::find(const char* id) const
{
    return *_document.GetElementById(id);
}

const std::vector<MapFeaturesModel::Tile>& LibraryPanel::shown() const
{
    return _model.isSearching() ? _model.found() : _model.tiles();
}

bool LibraryPanel::act(const UiAct& act)
{
    const Rml::EventId id = act.kind;

    if (act.name == SEARCH && id == Rml::EventId::Change)
    {
        _marked.clear();
        _model.search(shownText(act.typed));
        _grid.scrollToTop();
    }
    else if (act.name == KINDS && id == Rml::EventId::Change)
    {
        if (const int32_t kind = wholeNumberOf(act.typed).value_or(0); kind != _model.kind())
        {
            _model.showKind(kind);
            _grid.scrollToTop();
        }
    }
    else if (id != Rml::EventId::Click)
    {
        return act.name.starts_with("library-");
    }
    else if (act.name == SEARCH_CLEAR)
    {
        endSearch();
    }
    else if (act.name == PAGES)
    {
        _model.showPage(static_cast<PiecePage>(wholeNumberOf(act.value).value_or(0)));
        _grid.scrollToTop();
    }
    else if (act.name == SIDE_CHOICE)
    {
        _model.setSide(wholeNumberOf(act.value).value_or(0));
    }
    else if (act.name == VARIANT_CHOICE)
    {
        _model.setVariant(wholeNumberOf(act.value).value_or(0));
    }
    else if (act.name == TILES)
    {
        if (const std::optional<size_t> piece = _cells[static_cast<size_t>(wholeNumberOf(act.value).value_or(0))].piece;
            piece.has_value())
        {
            _marked.clear();
            _model.isSearching() ? _model.pickFound(*piece) : _model.pick(*piece);
        }
    }

    return act.name.starts_with("library-");
}

void LibraryPanel::startSearch()
{
    find(SEARCH).Focus();
}

bool LibraryPanel::isFocused() const
{
    return _document.GetContext()->GetFocusElement() == &find(SEARCH);
}

void LibraryPanel::endSearch()
{
    find(SEARCH).SetAttribute("value", "");
    _marked.clear();
    _model.search(CString());
}

void LibraryPanel::leaveSearch() const
{
    _document.Focus();
}

bool LibraryPanel::key(SDL_Keycode key)
{
    // The grid is laid out for what is typed now, which may not have been drawn yet.
    update();

    switch (key)
    {
        case SDLK_ESCAPE:
        {
            endSearch();
            leaveSearch();
            return true;
        }
        case SDLK_TAB:
        {
            leaveSearch();
            return true;
        }
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        {
            pickMarked();
            return true;
        }
        case SDLK_UP:
        case SDLK_DOWN:
        {
            markRows(key == SDLK_DOWN, 1);
            return true;
        }
        case SDLK_PAGEUP:
        case SDLK_PAGEDOWN:
        {
            markRows(key == SDLK_PAGEDOWN, rowsInView());
            return true;
        }
        case SDLK_LEFT:
        case SDLK_RIGHT:
        {
            // The text's own until a match is marked.
            if (!_marked.index().has_value())
            {
                return false;
            }

            _marked.moveNext(key == SDLK_RIGHT, _model.found().size());
            showMarked();
            return true;
        }
        default:
            return false;
    }
}

int32_t LibraryPanel::rowsInView() const
{
    if (_model.found().empty())
    {
        return 0;
    }

    return static_cast<int32_t>(_grid.height() / (_grid.place(_pieceCells.front()).height + TILE_GAP));
}

void LibraryPanel::markRows(bool isDown, int32_t rows)
{
    for (int32_t row = 0; row < rows; row++)
    {
        _marked.moveRow(isDown, _model.found().size(),
                        [this](size_t match)
                        {
                            const ScrollPlace& place = _grid.place(_pieceCells[match]);
                            return MarkedMatch::Place{.left = static_cast<int32_t>(place.left),
                                                      .top = static_cast<int32_t>(place.top)};
                        });
    }

    showMarked();
}

void LibraryPanel::showMarked()
{
    const std::optional<size_t> marked = _marked.index();

    if (!marked.has_value())
    {
        _grid.scrollToTop();
        return;
    }

    const size_t cell = _pieceCells[*marked];
    size_t heading = cell;

    while (_cells[heading].piece.has_value())
    {
        heading--;
    }

    // A group's first row shows with its name.
    if (_grid.place(heading + 1).top == _grid.place(cell).top)
    {
        _grid.show(heading);
    }

    _grid.show(cell);
    _grid.refresh();
}

void LibraryPanel::pickMarked()
{
    // With nothing typed there are no matches.
    if (_model.found().empty())
    {
        return;
    }

    // One already picked stays picked.
    if (const size_t match = _marked.picked(); !_model.found()[match].isPicked)
    {
        _model.pickFound(match);
    }

    leaveSearch();
}

void LibraryPanel::showPages()
{
    std::string rml;

    for (int32_t page = 0; page < static_cast<int32_t>(PiecePage::Count); page++)
    {
        const auto shownPage = static_cast<PiecePage>(page);
        rml += std::format("<button class=\"tab{}\" act=\"{}\" value=\"{}\">{}</button>",
                           shownPage == _model.page() ? " on" : "", PAGES, page, uiText(pageName(shownPage)));
    }

    find(PAGES).SetInnerRML(rml);
}

void LibraryPanel::showKinds()
{
    std::string rml;

    for (size_t kind = 0; kind < _model.kinds().size(); kind++)
    {
        rml += std::format("<option value=\"{}\"{}>{}</option>", kind,
                           static_cast<int32_t>(kind) == _model.kind() ? " selected" : "",
                           uiText(_model.kinds()[kind].name));
    }

    find(KINDS).SetInnerRML(rml);
}

void LibraryPanel::showChoices()
{
    find(CHOICES).SetInnerRML(
        _model.showsChoices() ? choicesRml(_model.sides(), _model.side(), _model.canChooseSide(), SIDE_CHOICE) +
                                    (_model.variants().empty() ? std::string()
                                                               : choicesRml(_model.variants(), _model.variant(),
                                                                            _model.canChooseVariant(), VARIANT_CHOICE))
                              : std::string());
}

void LibraryPanel::addRow(std::vector<ScrollPlace>& places, size_t first, size_t last, float& top)
{
    // A row is as high as its longest name.
    Rml::Element& grid = find(TILES);
    const float widest = TILE_WIDTH * _document.GetContext()->GetDensityIndependentPixelRatio();
    int32_t lines = 1;
    float left = 0.0f;
    const size_t start = places.size();

    for (size_t piece = first; piece < last; piece++)
    {
        lines = (std::max)(lines, linesOf(uiText(shown()[piece].piece.name), grid, widest));
        places.push_back({.left = left, .top = top, .width = TILE_WIDTH});
        _pieceCells.push_back(_cells.size());
        _cells.push_back({.piece = piece});
        left += TILE_WIDTH + TILE_GAP;
    }

    const float height = TILE_BOX_HEIGHT + NAME_HEIGHT + static_cast<float>(lines - 1) * NEXT_LINE;
    std::for_each(places.begin() + static_cast<ptrdiff_t>(start), places.end(),
                  [height](ScrollPlace& place) { place.height = height; });
    top += height + TILE_GAP;
}

void LibraryPanel::layOut()
{
    std::vector<ScrollPlace> places;
    _cells.clear();
    _pieceCells.clear();
    _shownWidth = _grid.width();
    const auto across =
        static_cast<size_t>((std::max)(1.0f, std::floor((_shownWidth + TILE_GAP) / (TILE_WIDTH + TILE_GAP))));
    float top = 0.0f;
    const auto addGroup = [&](size_t first, size_t count)
    {
        for (size_t at = first; at < first + count; at += across)
        {
            addRow(places, at, (std::min)(at + across, first + count), top);
        }
    };

    const auto addHeading = [&](std::string text)
    {
        places.push_back({.top = top + HEADING_TOP, .height = HEADING_HEIGHT});
        _cells.push_back({.heading = std::move(text)});
        top += HEADING_TOP + HEADING_HEIGHT + HEADING_BOTTOM;
    };

    if (!_model.isSearching())
    {
        addGroup(0, _model.tiles().size());
    }
    else if (_model.found().empty())
    {
        addHeading(uiText(resourceText(IDS_NO_MATCHES)));
    }

    for (const MapFeaturesModel::Group& group : _model.groups())
    {
        addHeading(uiText(std::string_view(group.heading)));
        addGroup(group.first, group.count);
    }

    _grid.setPlaces(std::move(places), top);
}

ScrollThing LibraryPanel::thingOf(size_t cell)
{
    if (!_cells[cell].piece.has_value())
    {
        return {.classes = "heading", .rml = _cells[cell].heading};
    }

    const size_t index = *_cells[cell].piece;

    if (_model.isSearching())
    {
        // Drawn the first time it shows.
        _model.foundPicture(index);
    }

    const MapFeaturesModel::Tile& tile = shown()[index];
    const float boxWidth = TILE_WIDTH - PICTURE_MARGIN * 2.0f;
    const float boxHeight = TILE_BOX_HEIGHT - PICTURE_MARGIN * 2.0f;
    std::string picture;

    if (!tile.picture->isEmpty())
    {
        const float scale = tile.picture->scaleIn(boxWidth, boxHeight, LARGEST_PICTURE);
        const auto width = static_cast<float>(tile.picture->size().cx) * scale;
        const auto height = static_cast<float>(tile.picture->size().cy) * scale;
        picture = std::format("<img src=\"{}{}\" style=\"left: {}dp; top: {}dp; width: {}dp; height: {}dp;\"/>",
                              PIECE_PICTURE, numberOf(tile.picture), (TILE_WIDTH - width) / 2.0f,
                              (TILE_BOX_HEIGHT - height) / 2.0f, width, height);
    }

    const std::string name = uiText(tile.piece.name);
    const bool isMarked = _model.isSearching() && _marked.index() == index;
    return {.classes = std::format("tile{}{}{}", tile.isPicked ? " on" : "", isMarked ? " marked" : "",
                                   tile.isEnabled ? "" : " off"),
            .rml = std::format(R"(<div class="picture" style="height: {}dp;">{}</div><div class="name">{}</div>)",
                               TILE_BOX_HEIGHT, picture, name),
            .title = name};
}

uint64_t LibraryPanel::numberOf(const std::shared_ptr<Thumbnail>& picture)
{
    const auto [known, isNew] = _numbers.try_emplace(picture.get(), _lastNumber + 1);

    if (isNew)
    {
        _lastNumber++;
        _pictures.emplace(known->second, picture);
    }

    return known->second;
}

void LibraryPanel::forgetOldPictures()
{
    for (const auto& [number, picture] : _pictures)
    {
        WindowUi::forgetPicture(std::format("{}{}", PIECE_PICTURE, number));
    }

    _pictures.clear();
    _numbers.clear();
}

std::optional<WindowUi::Picture> LibraryPanel::picture(std::string_view name) const
{
    if (!name.starts_with(PIECE_PICTURE))
    {
        return std::nullopt;
    }

    const auto known = _pictures.find(wholeNumberOf<uint64_t>(name.substr(PIECE_PICTURE.size())).value_or(0));

    if (known == _pictures.end())
    {
        return std::nullopt;
    }

    return pictureOfThumbnail(*known->second);
}

void LibraryPanel::askStates()
{
    const auto [first, last] = _grid.inView();
    const std::span cells(_cells.begin() + static_cast<ptrdiff_t>(first), last - first);
    // Of the matches, those that show, and the one Enter picks.
    _model.update([&](size_t piece)
                  { return piece == _marked.picked() || std::ranges::contains(cells, piece, &Cell::piece); });
}

void LibraryPanel::update()
{
    if (_model.hasLostMatch())
    {
        _marked.clear();
        _model.search(shownText(rmlui_static_cast<Rml::ElementFormControl*>(&find(SEARCH))->GetValue()));
    }

    if (_shownListing != _model.listing())
    {
        _shownListing = _model.listing();
        forgetOldPictures();
        showPages();
        showKinds();
        layOut();
    }
    else if (_grid.width() != _shownWidth)
    {
        layOut();
    }

    askStates();

    if (_shownVersion != _model.version())
    {
        _shownVersion = _model.version();
        showChoices();
        find(CHOICES).SetClass("hidden", !_model.showsChoices());
        find(KINDS).SetClass("hidden", _model.kinds().empty() || _model.isSearching());
        find(PAGES).SetClass("hidden", _model.isSearching());
        find(SEARCH_CLEAR).SetClass("hidden", !_model.isSearching());
        _grid.refresh();
    }

    _grid.update();
}

std::optional<size_t> LibraryPanel::indexOf(std::string_view name) const
{
    const auto found = std::ranges::find_if(
        _cells, [&](const Cell& cell)
        { return cell.piece.has_value() && uiText(shown()[*cell.piece].piece.name) == uiText(name); });
    return found != _cells.end() ? std::optional(static_cast<size_t>(found - _cells.begin())) : std::nullopt;
}

Rml::Element* LibraryPanel::elementOf(size_t index)
{
    _grid.show(index);
    _grid.update();
    // Laid out now, for its place in the window.
    _document.GetContext()->Update();
    return _grid.elementOf(index);
}
