#include "stdafx.h"
#include "MapFeaturesModel.h"
#include "EditorText.h"
#include "MapView.h"
#include "ObjectLibrary.h"
#include "TileLibrary.h"
#include "network/MCMapUnits.h"
#include "resource.h"

#include <map>
#include <utility>

namespace
{
    constexpr int32_t NO_PICK = -1;
    /// <summary>A 'Mech's variants, A, W and J: their names are strings one after another.</summary>
    constexpr int32_t VARIANT_COUNT = 3;
    /// <summary>What stands between a page's name and its kind's over the matches: a single right angle quote.</summary>
    constexpr char HEADING_SEPARATOR[] = " \u203a ";
    constexpr auto PAGE_COUNT = static_cast<int32_t>(PiecePage::Count);

    std::vector<Thumbnail*> picturesOf(const std::vector<MapFeaturesModel::Tile>& tiles)
    {
        std::vector<Thumbnail*> pictures;
        std::ranges::transform(tiles, std::back_inserter(pictures),
                               [](const MapFeaturesModel::Tile& tile) { return tile.picture.get(); });
        return pictures;
    }
}

void MapFeaturesModel::start(bool forMatch)
{
    _isForMatch = forMatch;
    search(CString());
    // The view starts with the select tool, so nothing has to be put back; the shapes were the last map's.
    _isStarted = false;
    _page = PiecePage::Terrains;
    showPage(PiecePage::Terrains);
}

void MapFeaturesModel::cyclePage(int32_t delta)
{
    if (delta != 0)
    {
        search(CString());
    }

    // The matches' pictures are drawn again as they show.
    std::ranges::fill(_pictures, nullptr);

    for (Tile& tile : _found)
    {
        tile.picture.reset();
    }

    showPage(static_cast<PiecePage>((static_cast<int32_t>(_page) + delta + PAGE_COUNT) % PAGE_COUNT),
             delta == 0 ? _kind : 0);
}

void MapFeaturesModel::fillCatalogue()
{
    _catalogue.clear();
    _names.clear();

    if (tileLibrary == nullptr || objectLibrary == nullptr)
    {
        return;
    }

    for (int32_t page = 0; page < PAGE_COUNT; page++)
    {
        std::vector<PieceKind> kinds = kindsOf(static_cast<PiecePage>(page), _isForMatch);

        // A page without kinds is one.
        if (kinds.empty())
        {
            kinds.emplace_back();
        }

        for (size_t kind = 0; kind < kinds.size(); kind++)
        {
            for (Piece& piece : piecesOf(static_cast<PiecePage>(page), static_cast<int32_t>(kind)))
            {
                _names.push_back(
                    {.Name = static_cast<LPCTSTR>(piece.name), .Kind = static_cast<LPCTSTR>(kinds[kind].name)});
                _catalogue.push_back(std::move(piece));
            }
        }
    }

    _pictures.assign(_catalogue.size(), nullptr);
}

void MapFeaturesModel::search(const CString& typed)
{
    CString words = typed;
    words.Trim();
    _version++;
    _listing++;
    _found.clear();
    _foundPieces.clear();
    _groups.clear();
    _hasLostMatch = false;
    _isSearching = !words.IsEmpty();

    if (!_isSearching)
    {
        _catalogue.clear();
        _names.clear();
        _pictures.clear();
        return;
    }

    if (_catalogue.empty())
    {
        fillCatalogue();
    }

    // Each page's and kind's matches go together, in the order of the first of each.
    std::map<std::pair<PiecePage, int32_t>, size_t> places;
    std::vector<std::vector<size_t>> groups;

    for (const size_t match : MCSearchNames(_names, static_cast<LPCTSTR>(words)))
    {
        const Piece& piece = _catalogue[match];
        const auto [place, added] = places.try_emplace({piece.page, piece.kind}, groups.size());

        if (added)
        {
            groups.emplace_back();
        }

        groups[place->second].push_back(match);
    }

    for (const std::vector<size_t>& group : groups)
    {
        const std::string& kind = _names[group.front()].Kind;
        std::string heading = MCWindows1252::Utf8Of(static_cast<LPCTSTR>(pageName(_catalogue[group.front()].page)));

        if (!kind.empty())
        {
            heading += HEADING_SEPARATOR + MCWindows1252::Utf8Of(kind);
        }

        _groups.push_back({.heading = std::move(heading), .first = _found.size(), .count = group.size()});

        for (const size_t match : group)
        {
            _found.push_back({.piece = _catalogue[match], .picture = _pictures[match]});
            _foundPieces.push_back(match);
        }
    }
}

const Thumbnail& MapFeaturesModel::foundPicture(size_t index)
{
    const size_t match = _foundPieces[index];

    if (_pictures[match] == nullptr)
    {
        const Piece& piece = _catalogue[match];
        std::vector<size_t> together = {match};

        // An overlay's layouts share their scale.
        if (piece.page == PiecePage::Force)
        {
            together.clear();

            for (size_t i = 0; i < _catalogue.size(); i++)
            {
                if (_catalogue[i].page == piece.page && _catalogue[i].kind == piece.kind)
                {
                    together.push_back(i);
                }
            }
        }

        std::vector<Thumbnail*> pictures;

        for (const size_t i : together)
        {
            _pictures[i] = std::make_shared<Thumbnail>(pictureOf(_catalogue[i], PictureUse::NotCounted));
            pictures.push_back(_pictures[i].get());

            if (_pictures[i]->isEmpty())
            {
                // Its page doesn't show it either, as when its art can't be read: the next search doesn't find it.
                _names[i] = {};
                _hasLostMatch = true;
            }
        }

        if (piece.page == PiecePage::Force)
        {
            Thumbnail::shareScale(pictures);
        }
    }

    _found[index].picture = _pictures[match];
    return *_pictures[match];
}

void MapFeaturesModel::pickFound(size_t index)
{
    const Piece piece = _found[index].piece;

    // As the map maker would go to it: its page, then its kind.
    if (piece.page != _page)
    {
        showPage(piece.page, piece.kind);
    }
    else if (!_kinds.empty() && piece.kind != _kind)
    {
        showKind(piece.kind);
    }

    // The page's pieces as the view has them now: usable or not, picked or not.
    askPage();
    const auto tile =
        std::ranges::find_if(_tiles, [&piece](const Tile& entry) { return entry.piece.command == piece.command; });

    if (tile != _tiles.end())
    {
        pick(static_cast<size_t>(tile - _tiles.begin()));
    }
}

bool MapFeaturesModel::showsChoices() const
{
    return !_sides.empty() && (!_isSearching || std::ranges::any_of(_tiles, &Tile::isPicked));
}

int32_t MapFeaturesModel::pickedData() const
{
    const auto tile = std::ranges::find_if(_tiles, &Tile::isPicked);
    return tile != _tiles.end() ? tile->piece.data : NO_PICK;
}

int32_t MapFeaturesModel::dataOf(UINT command) const
{
    const auto tile =
        std::ranges::find_if(_tiles, [command](const Tile& entry) { return entry.piece.command == command; });
    return tile != _tiles.end() ? tile->piece.data : NO_PICK;
}

void MapFeaturesModel::showPage(PiecePage page, int32_t kind)
{
    // Another page than the first puts what was picked back, as does coming back to the first.
    if (page != PiecePage::Terrains || (_isStarted && _page != PiecePage::Terrains))
    {
        // By the page gone to, as the original does.
        if (page == PiecePage::Buildings)
        {
            _taker.takeBuilding(NO_PICK, NO_PICK);
        }
        else
        {
            _taker.takeUnit(NO_PICK, NO_PICK);
        }
    }

    freeKindsShapes();
    _isStarted = true;
    _page = page;
    _version++;
    _listing++;
    _kinds.clear();
    _sides.clear();
    _variants.clear();
    _tiles.clear();
    _canChooseSide = true;

    if (tileLibrary == nullptr || objectLibrary == nullptr)
    {
        return;
    }

    _kinds = kindsOf(page, _isForMatch);

    if (hasSides())
    {
        _sides = {{resourceText(_isForMatch ? IDS_SIDE_TEAM_1 : IDS_SIDE_ALLIED), MCMapSide::Team1},
                  {resourceText(_isForMatch ? IDS_SIDE_TEAM_2 : IDS_SIDE_ENEMY), MCMapSide::Team2}};

        if (_isForMatch)
        {
            _sides.push_back({resourceText(IDS_SIDE_THIRD), MCMapSide::Third});
        }

        if (page == PiecePage::Buildings)
        {
            _sides.push_back({resourceText(IDS_SIDE_NEUTRAL), MCMapSide::Neutral});
        }
        else
        {
            for (int32_t variant = 0; variant < VARIANT_COUNT; variant++)
            {
                _variants.push_back({resourceText(IDS_A + static_cast<UINT>(variant)), variant});
            }
        }

        _side = MCMapSide::Team2;
    }

    fillKind(static_cast<size_t>(kind) < _kinds.size() ? kind : 0);
}

void MapFeaturesModel::showKind(int32_t kind)
{
    unpick();
    freeKindsShapes();
    fillKind(kind);
}

void MapFeaturesModel::fillKind(int32_t kind)
{
    _kind = kind;
    _version++;
    _listing++;
    _tiles.clear();

    for (Piece& piece : piecesOf(_page, _kind))
    {
        // One with no picture, as when its art can't be read, isn't shown.
        if (Thumbnail picture = pictureOf(piece, PictureUse::Counted); !picture.isEmpty())
        {
            _tiles.push_back({.piece = std::move(piece), .picture = std::make_shared<Thumbnail>(std::move(picture))});
        }
    }

    if (_page == PiecePage::Force)
    {
        Thumbnail::shareScale(picturesOf(_tiles));
    }

    takeChoicesOf(_kind);
}

void MapFeaturesModel::takeChoicesOf(int32_t kind)
{
    if (_kinds.empty())
    {
        return;
    }

    if (_page == PiecePage::Buildings)
    {
        const std::vector<ObjectType>& types = objectLibrary->objectGroups[static_cast<size_t>(kind)].types;
        _canChooseSide = true;

        // A solo mission's turrets are the enemy's unless another side is chosen.
        if (!types.empty() && (types[0].objectClass & 0x7f) == OBJECT_CLASS_TURRET && !_isForMatch)
        {
            _side = MCMapSide::Team2;
        }
    }
    else if (_page == PiecePage::Units)
    {
        const std::vector<ObjectType>& types = objectLibrary->moverGroups[static_cast<size_t>(kind)].types;
        // The variants are for 'Mechs only.
        _canChooseVariant = !types.empty() && objectIdClass(types[0].frames[0].slots[0].id) != OBJECT_CLASS_VEHICLE;
    }
}

void MapFeaturesModel::freeKindsShapes()
{
    if (objectLibrary == nullptr || !hasSides())
    {
        return;
    }

    // Original behaviour (EB-077): only each type's first frame's shapes are freed.
    for (const Tile& tile : _tiles)
    {
        objectLibrary->freeShapes(tile.piece.art.id);
    }
}

void MapFeaturesModel::unpick()
{
    if (_page == PiecePage::Buildings)
    {
        _taker.takeBuilding(NO_PICK, NO_PICK);
    }
    else
    {
        _taker.takeUnit(NO_PICK, NO_PICK);
    }
}

void MapFeaturesModel::pickBuilding(const Tile& tile)
{
    const uint32_t id = tile.piece.art.id;
    // A kind that takes no part in links has no side, but for a vehicle bay.
    _canChooseSide = objectLibrary->canHaveSide(id);

    if (!_canChooseSide)
    {
        _side = MCMapSide::Neutral;
    }

    _taker.takeBuilding(static_cast<int32_t>(id), _side);
}

void MapFeaturesModel::pickUnit(const Tile& tile)
{
    _taker.takeUnit(static_cast<int32_t>(tile.piece.art.id), _variant << 16 | _side);
}

void MapFeaturesModel::pick(size_t index)
{
    Tile& tile = _tiles[index];

    if (!tile.isEnabled)
    {
        return;
    }

    if (!hasSides())
    {
        // The view asks for the picked piece's data as it takes the command.
        for (Tile& other : _tiles)
        {
            other.isPicked = &other == &tile;
        }

        _version++;
        _taker.takePiece(tile.piece.command);
    }
    else if (tile.isPicked)
    {
        unpick();
    }
    else if (_page == PiecePage::Buildings)
    {
        pickBuilding(tile);
    }
    else
    {
        pickUnit(tile);
    }

    askPage();
}

void MapFeaturesModel::pickAgain()
{
    if (const auto picked = std::ranges::find_if(_tiles, &Tile::isPicked); picked != _tiles.end())
    {
        // Put back first: the view takes a second pick of the same kind as putting it back.
        unpick();
        _page == PiecePage::Buildings ? pickBuilding(*picked) : pickUnit(*picked);
    }

    _version++;
    askPage();
}

void MapFeaturesModel::setSide(int32_t side)
{
    if (_canChooseSide)
    {
        _side = side;
        pickAgain();
    }
}

void MapFeaturesModel::setVariant(int32_t variant)
{
    if (_canChooseVariant)
    {
        _variant = variant;
        pickAgain();
    }
}

bool MapFeaturesModel::ask(Tile& tile)
{
    const CommandState state = _taker.stateOfPiece(tile.piece.command);
    // Two kinds' pictures may share a command: only the page's own is picked.
    const bool isPicked =
        state.isChecked && tile.piece.page == _page && tile.piece.kind == (_kinds.empty() ? 0 : _kind);
    const bool isChanged = state.isEnabled != tile.isEnabled || isPicked != tile.isPicked;
    tile.isEnabled = state.isEnabled;
    tile.isPicked = isPicked;
    _version += isChanged ? 1 : 0;
    return isChanged;
}

bool MapFeaturesModel::askPage()
{
    bool isChanged = false;

    for (Tile& tile : _tiles)
    {
        isChanged |= ask(tile);
    }

    return isChanged;
}

bool MapFeaturesModel::update(const std::function<bool(size_t)>& isShown)
{
    const bool isPageChanged = askPage();
    return updateFound(isShown) || isPageChanged;
}

bool MapFeaturesModel::updateFound(const std::function<bool(size_t)>& isShown)
{
    bool isChanged = false;

    for (size_t i = 0; i < _found.size(); i++)
    {
        if (isShown(i))
        {
            isChanged |= ask(_found[i]);
        }
    }

    return isChanged;
}
