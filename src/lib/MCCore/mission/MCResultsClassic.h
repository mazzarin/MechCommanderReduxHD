#pragma once

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): the mission's results as release 12 (0.7.3) drew them, pixel for
// pixel, as an RmlUi document (ui/classic/results.rml) over the results' own rows (mission/MCResultsMenu, both styles'):
// it works nothing out itself, and paints a part again only when the screen says its rows changed. What 0.7.3 never had
// is drawn in its look: REMATCH and RETRY SAME FORCE beside the way on, a co-op mission's players' tabs over the pilots'
// boxes, the salvage under each player's name, the line of the others' choices under the panel.

#include "logistics/MCClassicParts.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlScreen.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class MCResultsScreen;
class MCRmlModel;

/// <summary>The CLASSIC results' values in the results' model.</summary>
class MCResultsClassic
{
public:
    /// <summary>The CLASSIC results' document.</summary>
    static constexpr const char* Document = "classic/results.rml";

    explicit MCResultsClassic(MCResultsScreen& screen);

    /// <summary>The CLASSIC values and events put in the results' model.</summary>
    void Bind(MCRmlModel& model);
    /// <summary>The results switched to MODERN: the model let go; the salvage's scroll kept for the way back.</summary>
    void Unbind();
    /// <summary>The results' rows painted, the model told of the parts that draw anything else now.</summary>
    void Show();
    /// <summary>
    /// Each frame: a held scroll arrow's step, and everything painted again for a window of another size (its letters);
    /// nothing painted otherwise.
    /// </summary>
    void OnFrame();

    /// <summary>The salvage's list under the window's pixel <paramref name="point"/> (MCRmlScreen::DrawnListAt), and it scrolled.</summary>
    std::optional<MCRmlScreen::MCDrawnList> ListAt(Rml::Vector2i point) const;
    bool ScrollList(float pixels);
    /// <summary>
    /// A key: Port-only, the salvage scrolled by a row, a pane or to an end while it's longer than its box (release 12's
    /// took the mouse alone); whether it was one of its.
    /// </summary>
    bool OnKey(int key);

    /// <summary>
    /// The pictures the CLASSIC results can show, whatever the mission's end (MCResultsMenu::ReadPicturesAhead's), a
    /// <paramref name="match"/>'s or a campaign's; and the palette its fills name read.
    /// </summary>
    static std::vector<std::string> Pictures(bool match);

    /// <summary>Tabs' words set at a size (in window pixels), and each tab's width on the 1998 screen.</summary>
    struct MCTabsSet
    {
        int Size = 0;
        std::vector<int> Widths;
    };

    /// <summary>
    /// Tabs for <paramref name="names"/> in the room over the pilots' boxes, <paramref name="pixels"/> window pixels a
    /// 1998 pixel: at 1998's size, else smaller together; past the least size, the longest names cut.
    /// </summary>
    static MCTabsSet FitTabs(std::vector<std::string>& names, double pixels);

    /// <summary>For the tests: how the skin stands.</summary>
    struct MCSeen
    {
        /// <summary>The times <see cref="Show"/> painted, and the parts whose views were told of a change.</summary>
        uint64_t Painted = 0;
        uint64_t Told = 0;
        int SalvageOffset = 0;
        bool SalvageScrolls = false;
        /// <summary>The words drawn, part by part (UTF-8).</summary>
        std::vector<std::string> Words;
        /// <summary>The pictures drawn.</summary>
        std::vector<std::string> Pictures;
    };

    MCSeen Seen() const;

private:
    /// <summary>What the painting depends on besides the results: the window, the letters' size, and whose art is HD.</summary>
    struct MCPaintedFor
    {
        Rml::Vector2i Window;
        MCRmlGameFonts::MCLettering Lettering;
        MCRmlArt::MCHd Hd;

        bool operator==(const MCPaintedFor&) const = default;
    };

    MCPaintedFor PaintsFor() const;

    /// <summary>The panel's pilots' boxes.</summary>
    static constexpr size_t Boxes = MCClassicTokens::Results::BoxCount;

    /// <summary>One part of the page: its list's name in the model, and what it draws.</summary>
    struct MCPart
    {
        std::string Name;
        std::vector<MCDrawn> Drawn;
    };

    /// <summary>The parts, in the document's order.</summary>
    enum MCPartAt : size_t
    {
        Panel,
        Earned,
        Summary,
        Objectives,
        FirstBox,
        Salvage = FirstBox + Boxes,
        Column,
        Tabs,
        Choices,
        PartCount
    };

    /// <summary>Part <paramref name="part"/> as <paramref name="paint"/> paints it on the screen, told if it changed.</summary>
    template <typename Paint> void Keep(size_t part, const Paint& paint);
    void ShowSalvage();
    void ShowTabs();
    /// <summary>The tabs <paramref name="widths"/> wide drawn along <paramref name="strip"/>, in the panel's steel.</summary>
    void PaintTabs(MCPainter strip, const std::vector<int>& widths);
    void ShowWays();

    MCResultsScreen& _Screen;
    MCOptionalRef<MCRmlModel> _Model;
    std::array<MCPart, PartCount> _Parts;
    /// <summary>Port-only: a tab's words, its place in the switch over the boxes, and their size (inline styles).</summary>
    struct MCTabWords
    {
        std::string Text;
        std::string Box;
        std::string Words;

        bool operator==(const MCTabWords&) const = default;
    };

    std::vector<MCTabWords> _TabWords;

    /// <summary>The steel's colours in the panel last read, a campaign's own or 1998's.</summary>
    struct MCSteel
    {
        std::string Panel;
        SDL_Color Plain{};
        SDL_Color Lit{};
    };

    MCSteel _Steel;
    std::string _Haze;
    std::string _MoveOn;
    std::string _MoveOnHeld;
    std::string _Rematch;
    std::string _RematchHeld;
    MCClassicParts::MCScroll _Scroll;
    MCClassicParts::MCScrollHand _Hand{_Scroll};
    /// <summary>What both styles' document binds itself (the ways on, the switch), as last told.</summary>
    struct MCShared
    {
        bool Rematch = false;
        bool RematchLeads = false;
        bool RematchChosen = false;
        bool Retry = false;
        size_t Page = 0;
        size_t Pages = 0;

        bool operator==(const MCShared&) const = default;
    };

    std::optional<MCShared> _Shared;
    /// <summary>The window and the letters it was painted for.</summary>
    std::optional<MCPaintedFor> _PaintedFor;
    uint64_t _Painted = 0;
    uint64_t _Told = 0;
};
