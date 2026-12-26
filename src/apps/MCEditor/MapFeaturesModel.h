#pragma once

#include "PieceCatalog.h"
#include "network/MCNameSearch.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct CommandState;

// Port-only (Redux HD): what Map Features offers and what is picked in it, apart from the window that shows it
// (MapFeaturesPane on Windows, window/LibraryPanel): its pages, their kinds, the sides and variants, and the search
// through them all. 1998's was a floating tool bar (0x00527db0 on) of four by four pictures; the commands, messages and
// choices are its.

/// <summary>What takes the pieces picked: the view of the map.</summary>
class PieceTaker
{
public:
    virtual ~PieceTaker() = default;
    /// <summary>Takes a terrain's or overlay's command.</summary>
    virtual void takePiece(UINT command) = 0;
    /// <summary>Takes a building of side <paramref name="side"/>, or -1 and -1 for none.</summary>
    virtual void takeBuilding(int32_t id, int32_t side) = 0;
    /// <summary>The same for a unit, whose variant is in <paramref name="sideAndVariant"/>'s high word.</summary>
    virtual void takeUnit(int32_t id, int32_t sideAndVariant) = 0;
    /// <summary>Whether a piece's command can be taken now, and is the one taken.</summary>
    virtual CommandState stateOfPiece(UINT command) = 0;
};

class MapFeaturesModel
{
public:
    /// <summary>A piece shown, with its picture.</summary>
    struct Tile
    {
        Piece piece;
        std::shared_ptr<Thumbnail> picture;
        /// <summary>Whether it has something to paint on in what is selected.</summary>
        bool isEnabled = true;
        bool isPicked = false;
    };

    /// <summary>The matches of a page's kind, under its heading.</summary>
    struct Group
    {
        /// <summary>The page's name, then the kind's, in UTF-8.</summary>
        std::string heading;
        size_t first = 0;
        size_t count = 0;
    };

    /// <summary>A side or variant to choose.</summary>
    struct Choice
    {
        CString label;
        int32_t value = 0;
    };

    explicit MapFeaturesModel(PieceTaker& taker) : _taker(taker) {}

    /// <summary>Shows the first page, of a match's map or a solo one: another map's pieces may be others.</summary>
    void start(bool forMatch);
    /// <summary>
    /// Shows page <paramref name="page"/> at kind <paramref name="kind"/> if it has it, else at its first, putting back
    /// what was picked.
    /// </summary>
    void showPage(PiecePage page, int32_t kind = 0);
    /// <summary>Shows the page <paramref name="delta"/> after this one, or before; 0 draws its pictures again.</summary>
    void cyclePage(int32_t delta);
    void showKind(int32_t kind);
    /// <summary>Looks for <paramref name="typed"/> in every page; an empty one ends the search.</summary>
    void search(const CString& typed);

    /// <summary>Picks tile <paramref name="index"/> of <see cref="tiles"/>, or puts it back when it's picked.</summary>
    void pick(size_t index);
    /// <summary>The same for a match of the search: its page and kind are gone to first.</summary>
    void pickFound(size_t index);
    void setSide(int32_t side);
    void setVariant(int32_t variant);
    /// <summary>
    /// Asks the view again which of the page's pieces can be picked and which one is, and the same of the matches that
    /// <paramref name="isShown"/> says show: with much of the map selected, each takes a walk over it. A window asks again
    /// as it gets the time.
    /// </summary>
    /// <returns>Whether any of it changed.</returns>
    bool update(const std::function<bool(size_t)>& isShown);
    /// <summary>
    /// Asks of the matches alone: enough after a pick, a side or a variant, which asked of the page's pieces themselves.
    /// </summary>
    bool updateFound(const std::function<bool(size_t)>& isShown);
    /// <summary>The picture of match <paramref name="index"/>, drawn the first time it shows.</summary>
    const Thumbnail& foundPicture(size_t index);
    /// <summary>Whether a match drawn has no picture: the same search again leaves it out, as its page does.</summary>
    bool hasLostMatch() const { return _hasLostMatch; }

    /// <summary>The data of the piece picked, or of the one with command <paramref name="command"/>; else -1.</summary>
    int32_t pickedData() const;
    int32_t dataOf(UINT command) const;

    /// <summary>Whether <see cref="start"/> has shown a page yet.</summary>
    bool isStarted() const { return _isStarted; }
    PiecePage page() const { return _page; }
    const std::vector<PieceKind>& kinds() const { return _kinds; }
    int32_t kind() const { return _kind; }
    const std::vector<Tile>& tiles() const { return _tiles; }
    const std::vector<Choice>& sides() const { return _sides; }
    const std::vector<Choice>& variants() const { return _variants; }
    int32_t side() const { return _side; }
    int32_t variant() const { return _variant; }
    bool canChooseSide() const { return _canChooseSide; }
    bool canChooseVariant() const { return _canChooseVariant; }
    bool isSearching() const { return _isSearching; }
    const std::vector<Tile>& found() const { return _found; }
    const std::vector<Group>& groups() const { return _groups; }
    /// <summary>Whether the sides and variants show: with a search on, only while a piece is picked.</summary>
    bool showsChoices() const;
    /// <summary>Goes up as what is shown changes.</summary>
    uint64_t version() const { return _version; }
    /// <summary>Goes up as other pieces are listed: another page, kind or search.</summary>
    uint64_t listing() const { return _listing; }

private:
    void fillCatalogue();
    void fillKind(int32_t kind);
    /// <summary>Asks the view about <paramref name="tile"/>.</summary>
    /// <returns>Whether its state changed.</returns>
    bool ask(Tile& tile);
    bool askPage();
    void takeChoicesOf(int32_t kind);
    void freeKindsShapes();
    void unpick();
    void pickBuilding(const Tile& tile);
    void pickUnit(const Tile& tile);
    void pickAgain();
    bool hasSides() const { return _page == PiecePage::Buildings || _page == PiecePage::Units; }

    /// <summary>A 'Mech's variant at first: J, the last of A, W and J.</summary>
    static constexpr int32_t FIRST_VARIANT = 2;

    PieceTaker& _taker;
    bool _isForMatch = false;
    bool _isStarted = false;
    PiecePage _page = PiecePage::Terrains;
    std::vector<PieceKind> _kinds;
    int32_t _kind = 0;
    std::vector<Choice> _sides;
    std::vector<Choice> _variants;
    std::vector<Tile> _tiles;
    int32_t _side = 0;
    bool _canChooseSide = true;
    int32_t _variant = FIRST_VARIANT;
    bool _canChooseVariant = true;
    bool _isSearching = false;
    bool _hasLostMatch = false;
    /// <summary>Every page's pieces, their names and their pictures, once a search has begun.</summary>
    std::vector<Piece> _catalogue;
    std::vector<MCSearchName> _names;
    std::vector<std::shared_ptr<Thumbnail>> _pictures;
    std::vector<Tile> _found;
    std::vector<size_t> _foundPieces;
    std::vector<Group> _groups;
    uint64_t _version = 0;
    uint64_t _listing = 0;
};
