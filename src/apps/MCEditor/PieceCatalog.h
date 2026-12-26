#pragma once

#include "Thumbnail.h"

#include <optional>

struct ObjectGroup;

// Port-only (Redux HD): what the Map Features palette can place, page by page, apart from its pictures: the palette's
// pages show it, and its search looks through it (network/MCNameSearch.h).

/// <summary>The palette's pages, in its tabs' order.</summary>
enum class PiecePage : int32_t
{
    Terrains,
    Overlays,
    Force,
    Buildings,
    Units,
    Count,
};

/// <summary>A page's name, as on its tab.</summary>
CString pageName(PiecePage page);

/// <summary>
/// A kind of a page's pieces, as its list names it: one overlay's layouts, a group of buildings or units. A group the
/// other terrain set has names that set ("Turrets (Cermak)").
/// </summary>
struct PieceKind
{
    CString name;
    /// <summary>The overlay's kind, or the group's index in the object library.</summary>
    int32_t value = 0;
};

/// <summary>What a piece is drawn from: a texture's look, an overlay's layout, or a building or unit.</summary>
struct PieceArt
{
    /// <summary>The texture or the overlay's kind, and the texture's look.</summary>
    int32_t kind = 0;
    int32_t look = 0;
    /// <summary>The overlay's kind at each corner of the tile, where the layout is chosen by them.</summary>
    std::optional<std::array<int32_t, 4>> corners;
    /// <summary>A building's or unit's object id.</summary>
    uint32_t id = 0;
};

/// <summary>Something to place: a picture of the palette.</summary>
struct Piece
{
    PiecePage page = PiecePage::Terrains;
    /// <summary>Its kind's index in <see cref="kindsOf"/>, 0 on a page without kinds.</summary>
    int32_t kind = 0;
    /// <summary>The command its picture sends, or that its tool goes by in the view; its own only within its kind.</summary>
    UINT command = 0;
    /// <summary>A terrain's look, an overlay's kind; a building's or unit's type.</summary>
    int32_t data = 0;
    /// <summary>Empty for an overlay's layouts, which are known by their kind.</summary>
    CString name;
    PieceArt art;
};

/// <summary>
/// The kinds of <paramref name="page"/>, in its list's order; none on a page without a list. The infantry, the last kind of
/// unit, isn't among a match map's (<paramref name="forMatch"/>).
/// </summary>
std::vector<PieceKind> kindsOf(PiecePage page, bool forMatch = false);

/// <summary>
/// The pieces of kind <paramref name="kind"/> of <paramref name="page"/>, in the palette's order, but those with nothing
/// to draw in the map's tiles.
/// </summary>
std::vector<Piece> piecesOf(PiecePage page, int32_t kind);

/// <summary>The groups of the page of buildings or units.</summary>
const std::vector<ObjectGroup>& groupsOf(PiecePage page);
/// <summary>The corners <paramref name="art"/>'s layout is chosen by, or null.</summary>
const int32_t* cornersOf(const PieceArt& art);
/// <summary>The tile <paramref name="piece"/> is drawn from, NO_TILE for none; a terrain's or overlay's.</summary>
int32_t tileOf(const Piece& piece);

/// <summary>Whether drawing a picture counts as a use of its tile: a saved map lists the tiles in use.</summary>
enum class PictureUse
{
    /// <summary>1998's palette counted its pictures' tiles, so the pages do.</summary>
    Counted,
    /// <summary>A search's pictures leave the map's list, and the shapes in memory, as they were.</summary>
    NotCounted,
};

/// <summary>The picture of <paramref name="piece"/>, from the HD art pack where it has one; empty when there is none.</summary>
Thumbnail pictureOf(const Piece& piece, PictureUse use);
