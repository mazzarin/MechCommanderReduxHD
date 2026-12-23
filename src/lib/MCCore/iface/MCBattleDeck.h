#pragma once

#include "gui/MCGuiObject.h"
#include "gui/MCGuiRef.h"
#include "lib/MCVector3D.h"
#include "terrain/MCMinimap.h"
#include "ui/MCRmlArt.h"
#include "ui/MCRmlPips.h"
#include "ui/MCRmlScreen.h"

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class MCBattleModel;
class MCMover;
class MCOperationVideo;
class MCRmlModel;
struct MCHdMovieHold;
struct MCSmackTag;

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md, MODERN): the battle model's minimap in the deck's map well, the game's own
/// drawing on the screen under the deck, whose well is left open over it. A click on it moves the active view there, as
/// 1998's map page's did; with a support armed, the click is its target (MCTacticalInterface::MapTarget).
/// </summary>
class MCDeckMinimap : public MCGuiObject
{
public:
    /// <summary>Draws the minimap over its whole pane, the objectives' markers blinking.</summary>
    void Draw() override;
    void HandleEvent(MCGuiEvent& event) override;

    /// <summary>
    /// Puts the minimap's square at (<paramref name="x"/>, <paramref name="y"/>) on the screen,
    /// <paramref name="side"/> pixels a side (the deck's well, MCBattleDeck::PlaceMinimap).
    /// </summary>
    void Place(int32_t x, int32_t y, int32_t side);

    /// <summary>The world point under the screen point (<paramref name="x"/>, <paramref name="y"/>); none off the map.</summary>
    std::optional<MCVector3D> Target(int32_t x, int32_t y);

private:
    /// <summary>The minimap's square on the object's pane: all of it.</summary>
    MCMinimapSquare Square();

    /// <summary>A press on the map, which its release in the map moves the view for.</summary>
    bool _Dragging = false;
};

/// <summary>
/// Port-only (Redux HD; SPEC-menus.md, MODERN): the battle's deck, the battle's own interface drawn by RmlUi on the
/// deck's layer (MCRmlMenus::Deck), bound to the battle model: the map's well (<see cref="MCDeckMinimap"/> draws the map
/// under it), the bar's supports and orders, the cards by lance, the pages' tabs and the open page. It takes only its
/// own events (MCRmlLayer::HandleDeckEvent): the battlefield's clicks, drags and edge scrolling reach the game.
/// </summary>
class MCBattleDeck : public MCRmlScreen
{
public:
    MCBattleDeck();
    ~MCBattleDeck() override;

    /// <summary>The deck brought up to date with the battle each frame it shows.</summary>
    void OnFrame() override;
    /// <summary>The world point on the well's map under screen point (<paramref name="x"/>, <paramref name="y"/>); none off it.</summary>
    std::optional<MCVector3D> MapTarget(int32_t x, int32_t y) const;
    void OnDestroy() override;

    /// <summary>
    /// The pilot on the radio's video, <paramref name="movie"/> with its HD frames read ahead in <paramref name="held"/>
    /// or none, played in the top right corner (1998's played it in the map's video window) from now until
    /// <see cref="EndRadio"/>.
    /// </summary>
    void PlayRadio(std::unique_ptr<MCSmackTag> movie, std::shared_ptr<const MCHdMovieHold> held);
    /// <summary>The radio's video over: the corner empty.</summary>
    void EndRadio();
    /// <summary>Whether the radio's video plays and has shown a frame.</summary>
    bool RadioShown() const;
    /// <summary>The CHAT page's line given the keys, once the page shows (the CHAT key, as 1998's box took them).</summary>
    void FocusChat();

    /// <summary>A unit's card, as the deck shows it.</summary>
    struct MCCard
    {
        int PartId = 0;
        std::string Cls;
        std::string Name;
        std::string Outline;
        std::string Face;
        std::string Shade;
        int Condition = 0;
        int Health = 0;
        bool Radio = false;

        bool operator==(const MCCard&) const = default;
    };

    /// <summary>A lance's cards under its name.</summary>
    struct MCGroup
    {
        std::string Name;
        bool Picked = false;
        std::vector<MCCard> Units;

        bool operator==(const MCGroup&) const = default;
    };

    /// <summary>One of the bar's buttons: a support (its glyph, how many left) or an order (a range's letter, or a glyph).</summary>
    struct MCButton
    {
        int Index = 0;
        std::string Cls;
        std::string Glyph;
        std::string Count;
        std::string Letter;

        bool operator==(const MCButton&) const = default;
    };

    /// <summary>A page's tab.</summary>
    struct MCTab
    {
        int Index = 0;
        std::string Cls;
        std::string Word;

        bool operator==(const MCTab&) const = default;
    };

    /// <summary>A pilot's skill as a meter (DATA).</summary>
    struct MCSkill
    {
        std::string Name;
        int Fill = 0;

        bool operator==(const MCSkill&) const = default;
    };

    /// <summary>An objective as BRIEFING lists it.</summary>
    struct MCObjective
    {
        std::string Cls;
        std::string Num;
        std::string Text;
        std::string State;

        bool operator==(const MCObjective&) const = default;
    };

    /// <summary>A unit salvaged, as SALVAGE lists it.</summary>
    struct MCSalvageRow
    {
        std::string Picture;
        std::string Name;
        std::string Note;

        bool operator==(const MCSalvageRow&) const = default;
    };

    /// <summary>
    /// Something DATA's schematic draws in its well, in the screen's pixels from its top left: a part of the
    /// <c>diagram:</c> picture (its source and box in it, tinted its colour), or a box of colour (the effectiveness bar).
    /// </summary>
    struct MCDrawn
    {
        std::string Source;
        std::string Rect;
        int X = 0;
        int Y = 0;
        int W = 0;
        int H = 0;
        std::string Colour;

        bool operator==(const MCDrawn&) const = default;
    };

    /// <summary>A line of DATA's PAYLOAD list: its state's class, its words, an ammo's rounds.</summary>
    struct MCPayloadRow
    {
        std::string Cls;
        std::string Name;
        std::string Amount;

        bool operator==(const MCPayloadRow&) const = default;
    };

    /// <summary>A chat line (CHAT), its speaker in their colour, and whether it was said to the team.</summary>
    struct MCChatLine
    {
        std::string Name;
        std::string Colour;
        std::string Text;
        bool Team = false;

        bool operator==(const MCChatLine&) const = default;
    };

protected:
    void MakeModels(Rml::Context& context) override;
    void OnLoaded(Rml::ElementDocument& document) override;
    /// <summary>
    /// The pictures the model puts in (the bar's rows are a template's until its first frame fills them): the bar's
    /// glyphs, the ranges' reticle, the radio's mark and the force's pilots' faces.
    /// </summary>
    std::vector<std::string> LaterPictures() const override;

private:
    /// <summary>The model's values from the battle now.</summary>
    void Fill();
    /// <summary>The cards by lance, picked or not.</summary>
    void FillCards();
    /// <summary>The bar's supports and orders.</summary>
    void FillBar();
    /// <summary>The tabs and the open page's rows.</summary>
    void FillPages();
    /// <summary>DATA: the unit the battle model's DATA shows, its pilot and its schematic.</summary>
    void FillData(MCBattleModel& battle);
    /// <summary>BRIEFING: the home side's objectives, a timed one's time left in its status's place, as 1998's page writes it.</summary>
    void FillObjectives();
    /// <summary>SALVAGE: what is salvaged so far; a unit wrecked since it was listed drops off while the page is open.</summary>
    void FillSalvage(MCBattleModel& battle);
    /// <summary>CHAT: the match's every line, the name in its player's colour; the chat seen.</summary>
    void FillChat(MCBattleModel& battle);
    /// <summary>DATA's schematic and PAYLOAD for <paramref name="mover"/> (none: empty), as the view picked shows it.</summary>
    void FillSchematic(const std::shared_ptr<MCMover>& mover);
    /// <summary>
    /// The <c>diagram:</c> source of <paramref name="mover"/>'s part diagram at the deck's pixels now; empty for a unit
    /// without one or before the deck is laid out.
    /// </summary>
    std::string DiagramOf(MCMover& mover) const;
    /// <summary>The deck's screen pixels to a hundred MFD pixels of the schematic (three quarters of 1998's size).</summary>
    int DiagramScale() const;
    /// <summary>The minimap's object placed at the map well's box on the screen (made the first time).</summary>
    void PlaceMinimap();
    /// <summary>The map's edges' arrows: one on each edge with more map that way while zoomed.</summary>
    void FillEdges();
    /// <summary>The map scrolled a step the way of edge <paramref name="edge"/>'s arrow (1998's scroll buttons').</summary>
    static void StepEdge(size_t edge);
    /// <summary>The card the mouse is over now: its unit's part id; 0: none.</summary>
    int CardUnderMouse() const;

    std::unique_ptr<MCRmlModel> _Model;
    std::vector<MCGroup> _Groups;
    std::vector<MCButton> _Supports;
    std::vector<MCButton> _Orders;
    std::vector<MCTab> _Tabs;
    std::vector<MCButton> _Edges;
    std::vector<MCSkill> _Skills;
    std::vector<MCObjective> _Objectives;
    std::vector<MCSalvageRow> _Salvage;
    std::vector<MCChatLine> _Chat;
    std::string _Clock;
    std::string _Page;
    std::string _DataName;
    std::string _DataFace;
    std::string _DataMech;
    std::string _DataKind;
    std::string _DataShade;
    std::string _DataView;
    std::string _DataGround;
    std::vector<MCTab> _Views;
    std::vector<MCDrawn> _Parts;
    std::vector<MCDrawn> _Bars;
    std::vector<MCPayloadRow> _Payload;
    int _PlanWidth = 0;
    int _PlanHeight = 0;
    /// <summary>The view DATA shows: FRONT, REAR (a mech's), PAYLOAD (MCDataView).</summary>
    int _View = 0;
    /// <summary>The <c>diagram:</c> picture asked for last that wasn't made: asked for once, then shown once made.</summary>
    std::string _DiagramAsked;
    /// <summary>The parts' places of the <c>diagram:</c> picture shown (<see cref="_PlacesOf"/>), looked up as it changes.</summary>
    std::string _PlacesOf;
    std::vector<MCRmlArt::MCDiagramPart> _Places;
    int _DataHealth = 0;
    /// <summary>DATA's health pips at whole pixels.</summary>
    MCRmlPips _Pips;
    int _DataFire = 0;
    /// <summary>The minimap under the map's well, on the screen window.</summary>
    MCGuiHandle<MCDeckMinimap> _Minimap;
    /// <summary>The card the mouse was over last frame (its unit's part id; 0: none).</summary>
    int _OverCard = 0;
    /// <summary>The edge's arrow held down (none: none), and when the map steps again that way.</summary>
    std::optional<size_t> _HeldEdge;
    std::chrono::steady_clock::time_point _NextEdgeStep;
    /// <summary>The speaking pilot's callsign (empty: none speaks), and their video while it plays.</summary>
    std::string _Speaker;
    std::unique_ptr<MCOperationVideo> _Radio;
    /// <summary>
    /// The chat as last read (MCLogChat::Version), and how far CHAT's lines scrolled when last put on the newest.
    /// </summary>
    std::optional<uint64_t> _ChatSeen;
    std::optional<float> _ChatEnd;
    /// <summary>The chat line to the team (TEAM on) or to all, and whether it takes the keys as the page next shows.</summary>
    bool _ChatTeam = false;
    bool _FocusChat = false;
};
