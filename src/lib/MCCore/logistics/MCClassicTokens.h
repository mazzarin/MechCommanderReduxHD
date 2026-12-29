#pragma once

// Port-only (CLASSIC; SPEC-menus.md's INTERFACE STYLE): every value CLASSIC's pages are laid out, coloured and timed by,
// set here once and named by its job. Release 12 (0.7.3) drew these pages by hand, each with its own copies; the pages
// (logistics/MCClassicPainter's) and their documents (ui/classic/, through CssTokens) name these instead. Values stay as
// 1998's code wrote them (hex where it did), so each can be checked against its source. A value's name says its job:
// two that are equal by chance keep their own names; two with one job are one token.
//
// The job groups (Colour, Screen, Scroll, Tile, Rating, Blink) are named bare in the pages (using namespace); the
// places shared by pages (UnitRow, InventoryList, Lights, ChatBox) and each page's own (Campaign, Purchase, ...) by
// their group's name.
//
// What stays with the pages' code is what names 1998's data rather than a look: help, string and sound ids, art names,
// and counts of the data's own (a 'Mech's locations, the ranks).

#include "logistics/MCClassicPainter.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <utility>

namespace MCClassicTokens
{
    /// <summary>A zone of release 12's pages, as its PtInRect took it (the right and bottom edges left out).</summary>
    struct MCZone
    {
        int Left = 0;
        int Top = 0;
        int Right = 0;
        int Bottom = 0;

        constexpr bool Holds(int x, int y) const { return Left <= x && x < Right && Top <= y && y < Bottom; }
        /// <summary>Port-only: the zone <paramref name="by"/> wider to the right (the left column on a wide stage).</summary>
        constexpr MCZone Widened(int by) const { return {Left, Top, Right + by, Bottom}; }
    };

    /// <summary>
    /// Port-only (co-op's TRADE): rows a picture is drawn without, alike with those round them (a tab strip's between its
    /// words), so it's as much shorter: <see cref="From"/> from the picture's top.
    /// </summary>
    struct MCFold
    {
        int From = 0;
        int Rows = 0;
    };

    /// <summary>The rows <paramref name="folds"/> leave out.</summary>
    constexpr int RowsOf(std::span<const MCFold> folds)
    {
        int rows = 0;

        for (const MCFold& fold : folds)
        {
            rows += fold.Rows;
        }

        return rows;
    }

    // ---- Job groups ----

    /// <summary>Release 12's palette entries (the logistics palette, lsrupm05) shared by its pages.</summary>
    namespace Colour
    {
        /// <summary>Its black: a pane's well, a box's ground.</summary>
        inline constexpr uint8_t Black = 0x10;
        /// <summary>A picture's cleared pixels (entry 0, shown through).</summary>
        inline constexpr uint8_t Wiped = 0x00;
        /// <summary>A bar's bevel (the battle rating, a skill's bar, the payload): its light edge, its body, its dark edge.</summary>
        inline constexpr uint8_t BarLight = 0xe3;
        inline constexpr uint8_t BarMid = 0xe4;
        inline constexpr uint8_t BarDark = 0xe5;
        /// <summary>The labels' light cyan (the bar's light edge's entry): the switch to MODERN's icon.</summary>
        inline constexpr uint8_t LabelCyan = BarLight;
        /// <summary>A unit's icon's edge.</summary>
        inline constexpr uint8_t IconEdge = 0xea;
        /// <summary>A weapon's range: short (green), medium (blue), long (red); a list's heading's stripe, a clan mark.</summary>
        inline constexpr uint8_t ShortStripe = 0x0e;
        inline constexpr uint8_t MediumStripe = 0xe5;
        inline constexpr uint8_t LongStripe = 0xee;
    }

    /// <summary>The 1998 screen, and where its campaign pages' right part begins.</summary>
    namespace Screen
    {
        /// <summary>The 1998 screens' size, in their own pixels.</summary>
        inline constexpr int ScreenWidth = 640;
        inline constexpr int ScreenHeight = 480;
        /// <summary>
        /// Port-only: where 1998's campaign pages' right part begins (right of the left column, below the bar's row): on a
        /// stage wider than 16:9, PURCHASING's and the 'MECH BAY's is drawn larger from there (MCCampaignClassic).
        /// </summary>
        inline constexpr int PaneLeft = 0xd2;
        inline constexpr int PaneTop = 0xe;
        /// <summary>The right part's size: the screen's, less the left column and the bar's row.</summary>
        inline constexpr int PaneWidth = ScreenWidth - PaneLeft;
        inline constexpr int PaneHeight = ScreenHeight - PaneTop;
        /// <summary>Port-only: where the left column's headers' metal meets the frame (MCPainter::MCBand::Frame).</summary>
        inline constexpr int HeaderFrame = 209;
    }

    /// <summary>Release 12's MCScrollPane: its arrows' height, its slider's column's width, a held arrow's repeat.</summary>
    namespace Scroll
    {
        inline constexpr int ArrowHeight = 16;
        inline constexpr int SliderWidth = 13;
        /// <summary>A held arrow's repeat (release 12's 200 ms timer).</summary>
        inline constexpr uint64_t RepeatMs = 200;
    }

    /// <summary>A unit's tile, its icon carried, its outline, a MechWarrior's skill bar.</summary>
    namespace Tile
    {
        /// <summary>A unit's tile (release 12's MCMechBriefBlock): its size.</summary>
        inline constexpr int TileWidth = 0x34;
        inline constexpr int TileHeight = 0x2e;
        /// <summary>The icon release 12's PURCHASING and 'MECH BAY carried (their MCDragIcon): its side.</summary>
        inline constexpr int IconSize = 0x20;
        /// <summary>The icon carried: where it's put from the mouse as the mouse moves.</summary>
        inline constexpr int IconFromMouse = 0xf;
        /// <summary>A MechWarrior's icon picked up from a row: its top from the row's.</summary>
        inline constexpr int PilotIconFromRowY = 0x25;
        /// <summary>A unit's outline (its locations' armour) in its diagram.</summary>
        inline constexpr int OutlineWidth = 0x19;
        inline constexpr int OutlineHeight = 0x1e;
        /// <summary>A row's square well (a unit's, a MechWarrior's or a component's picture in it): its side.</summary>
        inline constexpr int SquareSize = 0x1e;
        /// <summary>A unit's small diagram's battle rating bar (a row's, the sale dialog's): its bottom row, its height full.</summary>
        inline constexpr int DiagramBarBottom = 0x1b;
        inline constexpr double DiagramBarPixels = 26.0;
        /// <summary>A MechWarrior's skill bar's width (MCClassicParts::PaintSkillBar).</summary>
        inline constexpr int SkillWidth = 0x36;
    }

    /// <summary>The battle rating's and the weapons' ranges' scales (1998's data, read alike by each page).</summary>
    namespace Rating
    {
        /// <summary>The battle rating at a full gauge, and the gauge's height there.</summary>
        inline constexpr double MostRating = 18010.0;
        inline constexpr double RatingPixels = 80.0;
        /// <summary>A weapon's range band by its long range: short under 76, medium under 151, long from there.</summary>
        inline constexpr float ShortRange = 76.0f;
        inline constexpr float MediumRange = 151.0f;
    }

    /// <summary>What blinks, and how fast.</summary>
    namespace Blink
    {
        /// <summary>A player's light blinking (MCClassicMatch::Lights).</summary>
        inline constexpr uint32_t LightBlinkMs = 500;
        /// <summary>A chat box's caret, flipped from when the box took the keys (release 12's MCLogChatInput).</summary>
        inline constexpr uint32_t CaretBlinkMs = 530;
    }

    // ---- Places shared by pages ----

    /// <summary>A 'MECH BAY row (release 12's repair blocks' InitWithoutPort, painted 0x19d wide) and its weapon list.</summary>
    namespace UnitRow
    {
        inline constexpr int RepairRowWidth = 0x19d;
        inline constexpr int RepairRowHeight = 0x70;
        /// <summary>A 'Mech row's weapon list's pane (its Init(0x62, 0x58, 0x135, 0x11)).</summary>
        inline constexpr int RowListLeft = 0x135;
        inline constexpr int RowListTop = 0x11;
        inline constexpr int RowListWidth = 0x62;
        inline constexpr int RowListHeight = 0x58;
        /// <summary>The weapon list's lines' gap under their font's height (the green font's + 2).</summary>
        inline constexpr int ListLineGap = 2;
    }

    /// <summary>CURRENT INVENTORY LISTING on PURCHASING and the 'MECH BAY (MCClassicInventory).</summary>
    namespace InventoryList
    {
        /// <summary>The list's pane (its MCListView, Init(0xb8, 0x10d, 8, 0x6b)) and its rows (InitRow's 0xad x 0x2b).</summary>
        inline constexpr int Left = 8;
        inline constexpr int Top = 0x6b;
        inline constexpr int Width = 0xb8;
        inline constexpr int Height = 0x10d;
        inline constexpr int RowHeight = 0x2b;
        inline constexpr int RowWidth = 0xad;
        inline constexpr int ContentWidth = Width - Scroll::SliderWidth;
        /// <summary>Where a unit carried over the list is taken as over it.</summary>
        inline constexpr MCZone Hover{7, 0x6a, 0xb3, 0x178};
        /// <summary>
        /// Port-only: PURCHASING's and the 'MECH BAY's pictures' bands below the bar's row (their left columns alike), top
        /// to bottom, for a stage wider than 640 (MCPainter::PictureInBands): the buttons' and CURRENT INVENTORY LISTING's
        /// metal, the list's black, INVENTORY INFORMATION's metal, its well's grey right of its words.
        /// </summary>
        inline constexpr std::array<MCPainter::MCBand, 5> PageBands = {
            {{14, 88, 150, 40, "art/wide_lspbk00_14.png", 209},
             {88, 102, 150, 40, "art/wide_lspbk00_88.png", 190, 2, {}, Screen::HeaderFrame},
             {102, 381, 100, 60, "art/wide_lspbk00_102.png", 193},
             {381, 394, 150, 40, "art/wide_lspbk00_381.png", 190, 2, {}, Screen::HeaderFrame},
             {394, 480, 182, 20, "art/wide_lspbk00_394.png", 209}}};
        /// <summary>
        /// Port-only: retail's PURCHASING and 'MECH BAY pictures (lspbk00, lsrbk00), which <see cref="PageBands"/>' pieces
        /// are cut from: another page (a fan campaign's, or a copy of these no release's pack has) draws its own (MCRmlArt's
        /// WideScheme).
        /// </summary>
        inline constexpr MCRmlArt::MCRetailPage PurchaseRetailPicture{
            .Pixels = 0x13cb58312a048ec9, .HdCopy = 0x1dbe51340cca5fff, .EarlierHdCopy = 0x81db2545511e30f3};
        inline constexpr std::string_view PurchasePicture = "art:logart/lspbk00";
        inline constexpr std::string_view MechBayPicture = "art:logart/lsrbk00";
        inline constexpr MCRmlArt::MCRetailPage MechBayRetailPicture{
            .Pixels = 0x43085cf39b93fea4, .HdCopy = 0x4748109948175356, .EarlierHdCopy = 0x61dcfae97114789d};
    }

    /// <summary>A match's players' lights in the bar's row (MCClassicMatch::Lights).</summary>
    namespace Lights
    {
        /// <summary>A light's left from the lights' left, and its size; its status's place and size in it.</summary>
        inline constexpr int LightsLeft = 216;
        inline constexpr int LightWidth = 38;
        inline constexpr int LightHeight = 16;
        inline constexpr int StatusTop = 2;
        inline constexpr int StatusSize = 11;
        /// <summary>
        /// The lights' backing (lsc_p0, the briefing bar's metal), under them on every screen that shows them in a match
        /// (release 12's MCLogistics::DrawScreenChrome): it covers PURCHASING's and the 'MECH BAY's INVENTORY title.
        /// </summary>
        inline constexpr std::string_view BackArt = "art:logart/lsc_p0";
        inline constexpr int BackLeft = 211;
        inline constexpr int BackWidth = 228;
        /// <summary>
        /// Port-only (the user's, 9 Dec): the backing's plain metal (from its column <see cref="PlainLeft"/>) also laid in
        /// the bar's gap between RP's box and the clock's, the same strip on every page: the HD pictures' gap held a 1998
        /// speck grown to a blot.
        /// </summary>
        inline constexpr int PlainLeft = 200;
    }

    /// <summary>
    /// Port-only (the user's, 9 Dec: "it should be one metal bar all the way across"): with HD art on, the bar from the
    /// lights' end to its right end is one strip of the menus' brushed metal (tools/upscale/bar_strip.py), under RP's box
    /// and the clock's, on every page and stage width, not the page's bar widened by repeated slices; its first
    /// <see cref="StripFeather"/> pixels fade in over the page's own bar, and RP is drawn again on it. Both are of today's
    /// pack alone, with no 1x file: 0.8.6 had those as bar_metal.png and bar_rp.png, and an update leaves a file the app
    /// no longer has where it was, so those names are never asked for again (its metal would lie over 1998's bar).
    /// </summary>
    namespace BarStrip
    {
        inline constexpr std::string_view Art = "art/bar_strip.png";
        /// <summary>
        /// Port-only (the user's, 13 Dec): the strip's and RP's keys among a page's wide pieces (MCRmlArt::WideScheme,
        /// MCHdArt::PieceHash: below any band's top row): the app's for retail's pages, a fan campaign's page its own, else
        /// none, its own bar showing.
        /// </summary>
        inline constexpr int StripKey = -1;
        inline constexpr int RpKey = -2;
        /// <summary>The key of the metal between the right part's label and RP (Inventory::LabelBand).</summary>
        inline constexpr int LabelKey = -3;
        /// <summary>The most lights a match shows (six players), the strip's left their end less its feather.</summary>
        inline constexpr int MostLights = 6;
        inline constexpr int StripFeather = 8;
        inline constexpr int Left = Lights::LightsLeft + MostLights * Lights::LightWidth - StripFeather;
        inline constexpr int Width = 1400;
        inline constexpr int Rows = 15;
        /// <summary>Where it ends: the bar's right end's last two columns, its bevel, are the page's.</summary>
        inline constexpr int Right = 638;
        inline constexpr std::string_view RpArt = "art/bar_strip_rp.png";
        inline constexpr int RpLeft = 494;
        inline constexpr int RpWidth = 26;
    }

    /// <summary>
    /// Release 12's chat box (MCLogChatInput) at its top left, 184 wide (and as much wider as the column it sits in on a
    /// wide stage): its TEAM button, and the box that takes the keys, right of TEAM to the box's end less 4, as tall as
    /// the box less a row.
    /// </summary>
    namespace ChatBox
    {
        inline constexpr int32_t Width = 184;
        inline constexpr int32_t Height = 26;
        inline constexpr int32_t TeamLeft = 1;
        inline constexpr int32_t TeamTop = 1;
        inline constexpr int32_t TeamWidth = 12;
        inline constexpr int32_t TeamHeight = 26;
        inline constexpr int32_t KeysLeft = 20;
        inline constexpr int32_t KeysTop = 1;
        inline constexpr int32_t KeysWidth = 160;
        inline constexpr int32_t KeysHeight = 25;
        /// <summary>The typed line's place in its box: from 20 in, a row 3 pixels under the last, its caret's first place.</summary>
        inline constexpr int32_t TextX = 0x14;
        inline constexpr int32_t FirstCaretX = 0x15;
        inline constexpr int32_t FirstRowLess = 0x18;
        inline constexpr int32_t RowGap = 3;
        /// <summary>The rows the box holds (the battle's chat refuses a third, as its DrawAndCheck(2)).</summary>
        inline constexpr size_t MostRows = 2;
        /// <summary>
        /// Port-only (the user's, 9 Dec): the line's rows 3 under the box's top (release 12's 1 sat on its edge), its caret
        /// a row above them as release 12's was (its rows from 1, its caret from 0).
        /// </summary>
        inline constexpr int32_t TextTop = 3;
        inline constexpr int32_t CaretTop = TextTop - 1;
    }

    // ---- Each page's own places ----

    /// <summary>The campaign pages' frame: its bar, the BRIEFING and deploy pages, the chat (MCCampaignClassic).</summary>
    namespace Campaign
    {
        /// <summary>The page's own palette entry (release 12's) for the parts the page painted itself.</summary>
        inline constexpr uint8_t TickerBack = 0xed;

        /// <summary>The bar (release 12's DrawScreenChrome): its buttons, the ticker, RP and the clock.</summary>
        inline constexpr int Buttons = 4;
        inline constexpr int ButtonLeft = 2;
        inline constexpr int ButtonTop = 0x10;
        inline constexpr int ButtonStep = 0x12;
        inline constexpr int ButtonWidth = 207;
        inline constexpr int ButtonHeight = 18;
        /// <summary>
        /// Port-only: TRADE's button, a fifth under 1998's four in a co-op campaign whose games all trade: the left
        /// column's list below gives up its row (MCClassicHost::RowsDown). It's the 'MECH BAY's, that one's word covered.
        /// </summary>
        inline constexpr int TradeButton = Buttons;
        inline constexpr int MostButtons = Buttons + 1;
        inline constexpr int TradeFace = Buttons - 1;
        inline constexpr std::string_view TradeHelp = "Trade with the other players";
        /// <summary>
        /// The left column's picture with TRADE's button: its rows from under 1998's buttons on moved down by a button, to
        /// a row in the list's black, which it's shorter by.
        /// </summary>
        inline constexpr int LoweredFrom = ButtonTop + Buttons * ButtonStep;
        inline constexpr int LoweredTo = 200;
        inline constexpr int TickerLeft = 3;
        inline constexpr int TickerTop = 3;
        inline constexpr int TickerWidth = 0xcd;
        inline constexpr int TickerHeight = 10;
        inline constexpr int PointsLeft = 0x209;
        inline constexpr int PointsTop = 2;
        inline constexpr int PointsWidth = 0x3d;
        inline constexpr int PointsRight = 0x244;
        inline constexpr int FiguresTop = 4;
        inline constexpr int ClockLeft = 0x24c;
        inline constexpr int ClockWidth = 0x32;
        inline constexpr int BackHeight = 0xc;
        inline constexpr int ClockTextLeft = 0x254;

        /// <summary>The bar's zones (release 12's ShowHoverHelp and HandleClick), inclusive.</summary>
        struct MCZone
        {
            int Left = 0;
            int Top = 0;
            int Right = 0;
            int Bottom = 0;

            constexpr bool Holds(int x, int y) const { return x >= Left && x <= Right && y >= Top && y <= Bottom; }
        };

        inline constexpr MCZone TickerZone{2, 2, 207, 12};
        inline constexpr std::array<MCZone, MostButtons> ButtonHover = {
            {{2, 16, 207, 32}, {2, 34, 207, 50}, {2, 52, 207, 68}, {2, 70, 207, 86}, {2, 88, 207, 104}}};
        inline constexpr std::array<MCZone, MostButtons> ButtonClick = {
            {{2, 16, 208, 32}, {2, 34, 208, 51}, {2, 52, 208, 68}, {2, 70, 208, 86}, {2, 88, 208, 104}}};
        inline constexpr MCZone PointsZone{524, 2, 588, 12};

        /// <summary>
        /// Release 12's slide between pages (MCLogistics::Transition): its place over the screen's right part, its time; a
        /// pane's picture with its emblem in place or a pixel right (PaneSlide's backX).
        /// </summary>
        inline constexpr int SlideX = 0xd3;
        inline constexpr int SlideY = 0x10;
        inline constexpr int SlideWidth = 0x1ab;
        inline constexpr int SlideHeight = 0x1ce;
        inline constexpr uint64_t SlideMs = 250;
        inline constexpr int EmblemInPlace = 0;
        inline constexpr int EmblemShifted = 1;

        /// <summary>
        /// Port-only: the widest window PURCHASING and the 'MECH BAY keep 1998's scale in (16:9): past its stage's width their
        /// right part (right of the left column, below the bar's row) is drawn larger, in 16:9's shares of the stage.
        /// </summary>
        inline constexpr int WidestPlainWidth = 1920;
        inline constexpr int WidestPlainHeight = 1080;

        /// <summary>
        /// Port-only: BRIEFING's picture's bands, top to bottom, for a stage wider than 640 (its left column taking the extra
        /// width): each band's slice, a stretch of the left column alike across (the bar's under the ticker, a header's metal,
        /// a pane's black between its edges), repeated across the extra width.
        /// </summary>
        inline constexpr std::array<MCPainter::MCBand, 6> Bands = {
            {{0, 14, 100, 40, "art/wide_lsbbk00_0.png", 209},
             {14, 88, 150, 40, "art/wide_lsbbk00_14.png", 209},
             {88, 102, 150, 40, "art/wide_lsbbk00_88.png", 190, 2, {}, Screen::HeaderFrame},
             {102, 330, 100, 60, "art/wide_lsbbk00_102.png", 193},
             {330, 345, 150, 40, "art/wide_lsbbk00_330.png", 190, 2, {}, Screen::HeaderFrame},
             {345, 480, 100, 60, "art/wide_lsbbk00_345.png", 204}}};
        /// <summary>
        /// Port-only: retail BRIEFING's picture (lsbbk00), which <see cref="Bands"/>' pieces are cut from: another page (a
        /// fan campaign's, or a copy of this one no release's pack has) draws its own (MCRmlArt's WideScheme).
        /// </summary>
        inline constexpr MCRmlArt::MCRetailPage RetailPicture{
            .Pixels = 0x54ec2b489c46dba7, .HdCopy = 0xc833c6f153144bd8, .EarlierHdCopy = 0xd92c429a71689e11};
        inline constexpr std::string_view Picture = "art:logart/lsbbk00";
        /// <summary>The page buttons' slice past their words, repeated across the extra width.</summary>
        inline constexpr int ButtonSliceLeft = 170;
        inline constexpr int ButtonSliceWidth = 30;

        /// <summary>BRIEFING's pictures and places (release 12's MCBriefingScreen).</summary>
        inline constexpr int MapLeft = 0x159;
        inline constexpr int MapTop = 0x1a;
        /// <summary>
        /// The map's box: release 12's (and 1998's) VfxMapPolygon corners are its first and last pixels, 283 across and down,
        /// which a campaign's 283 x 283 briefing map fills one picture pixel to a screen pixel.
        /// </summary>
        inline constexpr int MapSize = 0x273 - 0x159 + 1;
        inline constexpr std::array<int, 3> LabelTops = {0x18, 0x88, 0xf8};
        inline constexpr int LabelLeft = 0xd6;
        inline constexpr int LabelWidth = 129;
        inline constexpr int LabelHeight = 14;
        inline constexpr int LabelTonsRight = 0x13f;
        inline constexpr int LabelTonsDown = 4;
        inline constexpr int PanelLeft = 0x157;
        inline constexpr int PanelTop = 0x13f;
        inline constexpr int PanelWidth = 157;
        inline constexpr int PanelHeight = 39;
        inline constexpr int TonsRight = 0x1d9;
        inline constexpr int TonsTop = 0x149;
        inline constexpr int RampLeft = 0x15b;
        inline constexpr int RampTop = 0x155;
        inline constexpr int RampWidth = 0x95;
        inline constexpr int RampHeight = 0xe;
        inline constexpr double RampPixels = 149.0;
        inline constexpr int LaunchLeft = 0x20d;
        inline constexpr int LaunchTop = 0x148;
        inline constexpr int LaunchWidth = 94;
        inline constexpr int LaunchHeight = 19;
        inline constexpr int TabLeft = 0xc4;
        inline constexpr int TabTop = 0x65;
        inline constexpr int TabWidth = 13;
        inline constexpr int TabHeight = 231;
        /// <summary>Port-only: the tabs' rows between their words left out over TRADE's button's.</summary>
        inline constexpr std::array<MCFold, 4> TabFolds = {{{4, 4}, {109, 5}, {125, 5}, {220, 4}}};
        static_assert(RowsOf(TabFolds) == ButtonStep);
        inline constexpr int OperationLeft = 0xc;
        inline constexpr int OperationTop = 0x6f;
        inline constexpr int OperationWidth = 176;
        inline constexpr int OperationHeight = 132;
        inline constexpr uint64_t MovieDelayMs = 500;

        /// <summary>The chat's tab lit while a line waits unread, over the mission's tab art (release 12's ChatBlinkPort).</summary>
        inline constexpr int ChatBlinkLeft = 0xc5;
        inline constexpr int ChatBlinkWidth = 12;
        inline constexpr int ChatBlinkHeight = 121;
        /// <summary>Release 12's chat buttons' timers: a quarter second each way.</summary>
        inline constexpr uint64_t ChatBlinkMs = 250;

        /// <summary>
        /// Release 12's chat window on a match's BRIEFING (its MCLogChatWindow, made at (7, 68) 191 x 257 and moved to (2,
        /// 101), 231 rows high, by SetUpBriefingScreen): its frame along its bottom (194 wide, cut at the window's edge),
        /// its history pane 6 in (184 wide with its column, as high as the window less the frame and 7), its box 33 rows up
        /// from its bottom; on a wide stage as much wider as the left column.
        /// </summary>
        inline constexpr int ChatLeft = 2;
        inline constexpr int ChatTop = 0x65;
        inline constexpr int ChatWidth = 0xbf;
        inline constexpr int ChatHeight = 0xe7;
        inline constexpr std::string_view ChatFrameArt = "art:logart/lsbdw04";
        inline constexpr int ChatFrameWidth = 194;
        inline constexpr int ChatFrameHeight = 37;
        /// <summary>
        /// Port-only (the user's, 29 Dec: "the excessive repeat when we stretch a texture for ultrawide"): the frame's band
        /// for a wide stage: 1998's room page has the same frame at its rows 295 to 332, so its pieces are that page's
        /// there (tools/upscale/chat_frame_pieces.py), and retail's frame they're cut for.
        /// </summary>
        inline constexpr MCPainter::MCBand ChatFrameBand{0, ChatFrameHeight, 98, 40, "art/wide_lsbdw04_0.png", 177};
        inline constexpr MCRmlArt::MCRetailPage ChatFrameRetailPicture{.Pixels = 0xc2e4f504da846d16,
                                                                       .HdCopy = 0x39152abfb6e1c1f1};
        inline constexpr int ChatInset = 6;
        inline constexpr int ChatPaneWidth = 0xb8;
        inline constexpr int ChatPaneHeight = ChatHeight - ChatFrameHeight - 7;
        inline constexpr int ChatHistoryWidth = ChatPaneWidth - Scroll::SliderWidth;
        inline constexpr int ChatBoxUp = 0x21;
        inline constexpr int ChatBoxLeft = ChatLeft + ChatInset;
        inline constexpr int ChatBoxTop = ChatTop + ChatHeight - ChatBoxUp;
        /// <summary>The caret's colour (release 12's 0x1f; the history's and the box's ground are Colour::Black) and width.</summary>
        inline constexpr uint8_t CaretColour = 0x1f;
        inline constexpr int CaretWidth = 1;

        /// <summary>Release 12's DrawDropZoneMarker: from x 0x157 at each lance's line, bent halfway to its zone's cross.</summary>
        inline constexpr int MarkFromX = 0x157;
        inline constexpr float MarkBendFrom = 351.0f;
        inline constexpr float MarkBendShare = 0.5f;
        inline constexpr std::array<int, 3> MarkLines = {0x24, 0x94, 0x104};
        inline constexpr float MarkArm = 2.0f;
        inline constexpr float MarkCorner = 1.0f;
        inline constexpr uint8_t MarkColour = 0x1f;
        inline constexpr int CoveredWidth = 50;
        inline constexpr int CoveredHeight = 43;
        /// <summary>A covered slot's picture, in from its slot's top left.</summary>
        inline constexpr int CoveredInset = 1;
        inline constexpr int SlotFillWidth = 0x32;
        inline constexpr int SlotFillHeight = 0x2c;
        inline constexpr std::array<int, 6> SlotTops = {0x28, 0x58, 0x98, 0xc8, 0x108, 0x138};
        inline constexpr int EvenSlotLeft = 0xdf;
        inline constexpr int OddSlotLeft = 0x115;
        inline constexpr int BoxLeft = 0xd3;
        inline constexpr int BoxTop = 0x16f;
        inline constexpr int BoxWidth = 0x1ab;
        inline constexpr int BoxHeight = 0x6f;
        inline constexpr int BoxBlankWidth = 0x1aa;
        inline constexpr int BoxBlankHeight = 0x6e;
        /// <summary>The unit box's weapon list: a 'MECH BAY row's (UnitRow's), further right.</summary>
        inline constexpr int BoxListLeft = 0x143;
        inline constexpr int BoxListTop = UnitRow::RowListTop;
        inline constexpr int BoxListWidth = UnitRow::RowListWidth;
        inline constexpr int BoxListHeight = UnitRow::RowListHeight;
        inline constexpr int BoxTonsLeft = 0x16c;
        inline constexpr double BoxTonsPixels = 55.0;

        /// <summary>The mission pane (its MCScrollPane, Init(0xb9, 0xdb, 7, 0x6b)) and its text's margin.</summary>
        inline constexpr int MissionLeft = 7;
        inline constexpr int MissionTop = 0x6b;
        inline constexpr int MissionWidth = 0xb9;
        inline constexpr int MissionHeight = 0xdb;
        inline constexpr int MissionTextWidth = MissionWidth - 0x11;
        /// <summary>The text's port: as wide as the pane less its column and its own margin (0xb3).</summary>
        inline constexpr int MissionPortWidth = 0xb3;
        inline constexpr int MissionLeast = 0xbf;
        inline constexpr int MissionMargin = 2;
        inline constexpr int MissionBottom = 10;

        /// <summary>READY AREA (its MCListView, Init(0xc4, 0x7a, 7, 0x15e)) and its tiles' layout.</summary>
        inline constexpr int ReadyLeft = 7;
        inline constexpr int ReadyTop = 0x15e;
        inline constexpr int ReadyWidth = 0xc4;
        inline constexpr int ReadyHeight = 0x7a;
        inline constexpr int ReadyColumns = 3;
        inline constexpr int ReadyColumnWidth = 0x38;
        inline constexpr int ReadyRowHeight = 0x34;
        inline constexpr int ReadyInLeft = 4;
        inline constexpr int ReadyInTop = 3;

        /// <summary>The drag icon's place under the mouse (release 12's MCDragIcon).</summary>
        inline constexpr int IconFromMouseX = 0x1a;
        inline constexpr int IconFromMouseY = 0x17;

        /// <summary>BRIEFING's zones (release 12's ShowHoverHelp, HandleClick), inclusive.</summary>
        inline constexpr MCZone SlotsZone{222, 26, 329, 355};
        inline constexpr MCZone LaunchHover{525, 328, 617, 345};
        inline constexpr MCZone BoxZone{211, 367, 637, 477};
        inline constexpr MCZone ReadyZone{7, 349, 202, 471};
        inline constexpr MCZone UpperTabHover{194, 103, 206, 221};
        inline constexpr MCZone LowerTabHover{194, 224, 206, 329};
        inline constexpr MCZone UpperTabClick{194, 103, 208, 221};
        inline constexpr MCZone LowerTabClick{194, 223, 208, 329};
        inline constexpr MCZone LaunchClick{517, 330, 622, 347};
        /// <summary>A tile's hover help: READY AREA's left of this x, a slot's right of it.</summary>
        inline constexpr int TileHelpSplit = 0xd1;

        /// <summary>A held scroll arrow's repeat on this page's panes.</summary>
        inline constexpr uint64_t ArrowRepeatMs = Scroll::RepeatMs;

        /// <summary>
        /// Release 12's message box (MCReusableDialog): its pieces (a top, two lines a middle piece, a bottom) centred on the
        /// screen, its text, its OK (MCLogDialogButton's 0x3f x 0xe, 0x17 above the bottom).
        /// </summary>
        inline constexpr int MessageWidth = 178;
        inline constexpr int MessageTopHeight = 26;
        inline constexpr int MessageMiddleHeight = 30;
        inline constexpr int MessageBottomHeight = 31;
        inline constexpr int MessageCentreX = 0x140;
        inline constexpr int MessageCentreY = 0xf0;
        inline constexpr int MessageTextLeft = 0xc;
        inline constexpr int MessageTextDown = 2;
        inline constexpr int MessageLineGap = 3;
        inline constexpr int MessageWrapWidth = MessageWidth - 0x19;
        inline constexpr int MessageOkLeft = 0x68;
        inline constexpr int MessageOkUp = 0x17;
        inline constexpr int MessageOkWidth = 0x3f;
        inline constexpr int MessageOkHeight = 0xe;
        inline constexpr int LinesPerPiece = 2;
        /// <summary>
        /// The refit question (release 12's MCRefitDialog): its words (six lines with the gaps), its parts' column, its OK
        /// left of CANCEL.
        /// </summary>
        inline constexpr int RefitWordsLines = 6;
        inline constexpr int RefitItemLeft = 0x14;
        inline constexpr int RefitOkLeft = 0x23;
    }

    /// <summary>PURCHASING (MCPurchaseClassic).</summary>
    namespace Purchase
    {
        /// <summary>The store (its MCListView, Init(0x1aa, 0x1cc, 0xd3, 0x11) over lsrbk01), its rows (0x19a x 0x70).</summary>
        inline constexpr int StoreLeft = 0xd3;
        inline constexpr int StoreTop = 0x11;
        inline constexpr int StoreWidth = 0x1aa;
        inline constexpr int StoreHeight = 0x1cc;
        inline constexpr int StoreRowHeight = 0x70;
        inline constexpr int StoreRowWidth = 0x19a;
        inline constexpr int StoreContentWidth = StoreWidth - Scroll::SliderWidth;
        /// <summary>The pilots' rows' width after a hire (release 12's RemovePilot).</summary>
        inline constexpr int NarrowedWidth = StoreWidth - 0x10;
        inline constexpr int StoreBackgroundWidth = 412;
        inline constexpr int StoreBackgroundHeight = 462;
        inline constexpr int RowArtWidth = 413;

        /// <summary>A store row's parts (release 12's purchase blocks' DrawRow).</summary>
        inline constexpr int NameArtLeft = 5;
        inline constexpr int NameArtTop = 4;
        inline constexpr int MechNameWidth = 100;
        inline constexpr int NameArtWidth = 200;
        inline constexpr int NameArtHeight = 12;
        inline constexpr int ScaleLeft = 0x13a;
        inline constexpr int ScaleTop = 6;
        inline constexpr int ScaleWidth = 14;
        inline constexpr int ScaleHeight = 100;
        inline constexpr int PictureLeft = 0xed;
        inline constexpr int PictureTop = 6;
        inline constexpr int PictureWidth = 0x4b;
        inline constexpr int PictureHeight = 100;
        inline constexpr int SoldOutWipeTop = 5;
        inline constexpr int SquareLeft = 7;
        inline constexpr int SquareTop = 0x22;
        inline constexpr int MechOutlineLeft = 3;
        inline constexpr int VehicleOutlineLeft = 9;
        inline constexpr int PilotPortraitTop = 0x26;
        inline constexpr int PartPictureWidth = 175;
        inline constexpr int WeaponsLeft = 0x14a;
        inline constexpr int WeaponsTop = 4;
        inline constexpr int StockTop = 0x12;
        inline constexpr int MechStockLeft = 0x29;
        inline constexpr int PartStockLeft = 0x26;
        inline constexpr int VehicleStockLeft = 0x25;
        inline constexpr int PilotCostLeft = 0x1f;
        inline constexpr int CostLeft = 0x52;
        inline constexpr int MechTextLeft = 0x51;
        inline constexpr int TextRight = 0xa7;
        inline constexpr std::array<int, 3> MechTextRows = {0x23, 0x2c, 0x35};
        inline constexpr std::array<int, 3> VehicleTextRows = {0x24, 0x2d, 0x36};
        inline constexpr int DescriptionLeft = 6;
        inline constexpr int DescriptionTop = 0x44;
        inline constexpr int VehicleDescriptionTop = 0x43;
        inline constexpr int PilotDescriptionLeft = 8;
        inline constexpr int PilotDescriptionTop = 0x48;
        inline constexpr int DescriptionWidth = 0xc6;
        inline constexpr int DescriptionHeight = 0x25;
        inline constexpr int VehicleDescriptionHeight = 0x26;
        inline constexpr int RankLeft = 0x9a;
        inline constexpr int RankTop = 0x2a;
        inline constexpr int SkillLeft = 0x54;
        inline constexpr std::array<int, 4> SkillTops = {0x22, 0x2b, 0x34, 0x3d};
        inline constexpr int PipLeft = 0xe;
        inline constexpr int PipTop = 0x22;

        /// <summary>A 'Mech row's battle rating bar (80 pixels at 18010, its bottom at y 0x58).</summary>
        inline constexpr int BarLeft = 0xda;
        inline constexpr int BarRight = 0xe0;
        inline constexpr int BarBottom = 0x58;

        /// <summary>A 'Mech row's variant buttons: their x (A, W, J), their top, size and height.</summary>
        inline constexpr std::array<int, 3> VariantLefts = {0x9a, 0xac, 0xbe};
        inline constexpr int VariantTop = 5;
        inline constexpr int VariantSize = 19;
        inline constexpr int VariantHeight = 18;

        /// <summary>The page's zones (release 12's ShowHelpFor and Click; right and bottom edges left out).</summary>
        inline constexpr std::array<MCZone, 4> TabHover = {{{0xc6, 0x66, 0xcf, 0x95},
                                                            {0xc6, 0x97, 0xcf, 0xef},
                                                            {0xc6, 0xf1, 0xcf, 0x140},
                                                            {0xc6, 0x141, 0xcf, 0x17c}}};
        inline constexpr std::array<MCZone, 4> TabClick = {{{0xc2, 0x67, 0xd1, 0x95},
                                                            {0xc2, 0x96, 0xd1, 0xf1},
                                                            {0xc2, 0xf2, 0xd1, 0x140},
                                                            {0xc2, 0x141, 0xd1, 0x17c}}};
        inline constexpr MCZone StoreColumnHover{0x270, 0x10, 0x27d, 0x1dd};
        inline constexpr MCZone StoreHover{0xd3, 0x10, 0x270, 0x1dd};
        /// <summary>A 'Mech row's help zones (local, right and bottom left out): its A W J and its battle rating bar.</summary>
        inline constexpr std::array<MCZone, 3> VariantHover = {
            {{0x9a, 5, 0xab, 0x15}, {0xac, 5, 0xbd, 0x15}, {0xbe, 5, 0xd0, 0x15}}};
        inline constexpr MCZone RatingHover{0xd9, 5, 0xe1, 0x6a};
        /// <summary>A 'Mech row's A W J take a press strictly inside these; a vehicle row's art there isn't picked up.</summary>
        inline constexpr int VariantClickLeft = 0x9a;
        inline constexpr int VariantClickRight = 0xd0;
        inline constexpr int VariantClickTop = 5;
        inline constexpr int VariantClickBottom = 0x16;
        inline constexpr MCZone VehicleNoPickup{0x94, 5, 0xca, 0x16};

        /// <summary>The icon carried: where it's put from the mouse when picked up from the store, and as the mouse moves.</summary>
        inline constexpr int StorePickupFromMouse = 0x10;
        inline constexpr int StoreIconFromRowX = 6;
        inline constexpr int StoreIconFromRowY = 0x21;

        /// <summary>The purchase dialog (release 12's MCPurchaseDlg, Init(0xe5, 0xa2, 0xb5, 0x9c)) and its parts.</summary>
        inline constexpr int DialogLeft = 0xe5;
        inline constexpr int DialogTop = 0xa2;
        inline constexpr int DialogFrameWidth = 178;
        inline constexpr int DialogFrameHeight = 153;
        inline constexpr int SpinLeft = 0x92;
        inline constexpr int SpinUpTop = 0x53;
        inline constexpr int SpinDownTop = 0x5b;
        inline constexpr int SpinWidth = 9;
        inline constexpr int SpinHeight = 7;
        inline constexpr int AcceptLeft = 0x3f;
        inline constexpr int CancelLeft = 0x76;
        inline constexpr int ButtonsTop = 0x82;
        inline constexpr int ButtonWidth = 49;
        inline constexpr int ButtonHeight = 14;
        inline constexpr int DialogPictureLeft = 10;
        inline constexpr int DialogPictureTop = 0x1b;
        inline constexpr int DialogPictureSize = 30;
        /// <summary>
        /// Port-only (the user's, 17 Dec): the dialog's words as far from its picture as an inventory row's are from its
        /// own (5 pixels; release 12's were 2).
        /// </summary>
        inline constexpr int DialogWordsGap = 5;
        inline constexpr int KindTitleLeft = 3;
        inline constexpr int KindTitleTop = 3;
        inline constexpr int KindTitleWidth = 172;
        inline constexpr int KindTitleHeight = 17;
        inline constexpr int LabelLeft = 0x15;
        inline constexpr int RemainingLeft = 0x16;
        inline constexpr int UnitsLeft = 0x91;
        inline constexpr int CostTop = 0x47;
        inline constexpr int QuantityLabelTop = 0x57;
        inline constexpr int RemainingTop = 0x6c;
        inline constexpr int FiguresRight = 0x8e;
        inline constexpr int QuantityLeft = 0x7e;
        inline constexpr int QuantityWidth = 0x11;
        inline constexpr int QuantityTop = 0x55;
        inline constexpr int TitleLeft = DialogPictureLeft + DialogPictureSize + DialogWordsGap;
        inline constexpr int TitleTop = 0x20;
        inline constexpr int SubtitleTop = 0x2e;
        inline constexpr MCZone AcceptZone{0x40, 0x83, 0x6f, 0x8f};
        inline constexpr MCZone CancelZone{0x77, 0x83, 0xa6, 0x8f};
        inline constexpr MCZone SpinUpZone{0x92, 0x53, 0x9b, 0x5a};
        inline constexpr MCZone SpinDownZone{0x92, 0x5b, 0x9b, 0x62};

        /// <summary>
        /// The picture a 'Mech's sale shows in the dialog: its bar's left (two pixels wide, the outline 2 right of it), its
        /// bottom row, and the pixels at a full battle rating; a vehicle's outline is the 'Mech's 1 right.
        /// </summary>
        inline constexpr int SaleBarLeft = 2;
        inline constexpr int SaleOutlineFromBar = 2;
        inline constexpr int VehicleDialogOutlineLeft = MechOutlineLeft + 1;
        /// <summary>
        /// Port-only (with HD art; the user's, 13 Dec: "the vehicle icon isn't centered"): a vehicle's outline at the
        /// 'Mech's place, its drawing centred in its outline's width (MCRmlArt's CentringShift): half a pixel off the
        /// box's middle at most (release 12's place left the Savannah's 7 pixels from the box's left, 4 from its right).
        /// </summary>
        inline constexpr int VehicleDialogOutlineCentred = MechOutlineLeft;
    }

    /// <summary>The 'MECH BAY (MCMechBayClassic).</summary>
    namespace MechBay
    {
        /// <summary>The force's pane (its MCListView, Init(0x1aa, 0x1cc, 0xd3, 0x11) over lsrbk01), its rows (0x19a x 0x70).</summary>
        inline constexpr int UnitsLeft = 0xd3;
        inline constexpr int UnitsTop = 0x11;
        inline constexpr int UnitsWidth = 0x1aa;
        inline constexpr int UnitsHeight = 0x1cc;
        inline constexpr int UnitsContentWidth = UnitsWidth - Scroll::SliderWidth;
        inline constexpr int UnitRowWidth = 0x19a;
        inline constexpr int UnitRowHeight = UnitRow::RepairRowHeight;
        inline constexpr int UnitsBackgroundWidth = 412;
        inline constexpr int UnitsBackgroundHeight = 462;

        /// <summary>
        /// The page's zones (release 12's MCRepairScreen::HandleEvent; right and bottom edges left out). Its bar's reach one
        /// pixel further right than PURCHASING's, and its briefing button's press stops two rows higher.
        /// </summary>
        inline constexpr int BarRight = 0xd0;
        inline constexpr MCZone BarReach{2, 2, BarRight + 1, 0x57};
        inline constexpr MCZone BriefingGap{2, 0x32, BarRight + 1, 0x34};
        inline constexpr MCZone PointsReach{0x19b, 4, 0x24a, 0xf};
        inline constexpr std::array<MCZone, 4> TabHover = {{{0xc6, 0x66, 0xd1, 0x95},
                                                            {0xc6, 0x97, 0xd1, 0xef},
                                                            {0xc6, 0xf1, 0xd1, 0x140},
                                                            {0xc6, 0x141, 0xcf, 0x17c}}};
        inline constexpr std::array<MCZone, 4> TabClick = {{{0xc2, 0x67, 0xd1, 0x95},
                                                            {0xc2, 0x96, 0xd1, 0xf1},
                                                            {0xc2, 0xf2, 0xd1, 0x140},
                                                            {0xc2, 0x141, 0xd1, 0x17c}}};
        inline constexpr MCZone UnitsColumnHover{0x270, 0x10, 0x27d, 0x1dd};
        inline constexpr MCZone UnitsHover{0xd3, 0x10, 0x270, 0x1dd};

        /// <summary>A 'Mech row's help zones (local, right and bottom edges left out): the pilot's, then the rest in order.</summary>
        inline constexpr MCZone PilotHover{1, 0x1c, 0x6a, 0x6c};
        inline constexpr std::array<MCZone, 10> RowHelpZones = {{{0x72, 5, 0x7a, 0x6a},
                                                                 {0x88, 2, 0xd2, 5},
                                                                 {0xea, 3, 299, 0x12},
                                                                 {0xea, 0x17, 299, 0x26},
                                                                 {0xea, 0x37, 299, 0x3f},
                                                                 {0xea, 0x4c, 299, 0x54},
                                                                 {0xea, 0x61, 299, 0x69},
                                                                 {0x134, 6, 0x195, 0xf},
                                                                 {0x134, 0x11, 0x195, 0x69},
                                                                 {0x81, 6, 0xe6, 0x6c}}};

        /// <summary>
        /// A 'Mech row's presses (local, edges in): its MechWarrior's panel (inside these), the 'Mech left of
        /// <see cref="WholeMechRight"/>, the knobs' rows, the buttons.
        /// </summary>
        inline constexpr int PilotPressRight = 100;
        inline constexpr int PilotPressTop = 0x1c;
        inline constexpr int PilotPressBottom = 0x6d;
        inline constexpr int WholeMechRight = 0xe7;
        inline constexpr int KnobReachLeft = 2;
        inline constexpr int KnobReachRight = 6;
        inline constexpr std::array<std::pair<int, int>, 3> KnobRows = {{{0x36, 0x3d}, {0x4b, 0x52}, {0x60, 0x67}}};
        inline constexpr int ButtonsRight = 299;
        inline constexpr std::pair<int, int> RefitRows = {3, 0x12};
        inline constexpr std::pair<int, int> RepairRows = {0x17, 0x26};

        /// <summary>A 'Mech row's weapon list on the screen: its pane's left (its lines' gap is UnitRow::ListLineGap).</summary>
        inline constexpr int ListLeft = UnitsLeft + UnitRow::RowListLeft;
        inline constexpr int ListContentRight = ListLeft + UnitRow::RowListWidth - Scroll::SliderWidth;
        inline constexpr int ListRight = ListLeft + UnitRow::RowListWidth;

        /// <summary>
        /// The icons carried (release 12's MCDragIcon): where a row's pick-up puts one from the mouse, where a move does;
        /// a part's picture, a 'Mech's and a vehicle's outlines, a MechWarrior's panel's corner in their row.
        /// </summary>
        inline constexpr int RowPickupFromMouse = 0x10;
        inline constexpr int VehicleIconSize = 0x1e;
        inline constexpr int PartPictureAt = 1;
        inline constexpr int PartPictureSize = 30;
        inline constexpr int MechOutlineLeft = 2;
        inline constexpr int MechOutlineTop = 1;
        inline constexpr int VehicleOutlineLeft = 2;
        inline constexpr int PilotIconFromRowX = 5;
    }

    /// <summary>
    /// Port-only (SPEC-menus.md's INTERFACE STYLE): the switch to MODERN, a black box on the bar as tall as the clock's:
    /// left of the clock's in the room, of RP's word on the campaign's pages, keeping to the bar's right end. Its picture
    /// (res/ui/art/style_switch.png) has the box's lit edges round it.
    /// </summary>
    namespace StyleSwitch
    {
        inline constexpr int BoxWidth = 17;
        inline constexpr int Edge = 1;
        inline constexpr int RoomLeft = 569;
        inline constexpr int CampaignLeft = 475;
        inline constexpr int Top = Campaign::PointsTop - Edge;
        inline constexpr int Width = BoxWidth + 2 * Edge;
        inline constexpr int Height = Campaign::BackHeight + 2 * Edge;
        inline constexpr int RoomRight = Screen::ScreenWidth - RoomLeft - BoxWidth - Edge;
        inline constexpr int CampaignRight = Screen::ScreenWidth - CampaignLeft - BoxWidth - Edge;
        /// <summary>On the campaign's pages, where the red help line says what it does.</summary>
        inline constexpr Campaign::MCZone Zone{CampaignLeft - Edge, Top, CampaignLeft - Edge + Width - 1,
                                               Top + Height - 1};
        inline constexpr std::string_view Help = "Switch to the modern menus (F7)";
        /// <summary>
        /// Its icon's colour (res/ui/art/style_switch_icon.png is white): the labels' light cyan (palette 0xe3) on
        /// retail's pages; on a fan campaign's own page, its RP's lettering's (the user's, 13 Dec: it stood out on
        /// their rust and tan bars), read from the page's RP (BarStrip's RpLeft and RpWidth, the bar's rows).
        /// </summary>
        inline constexpr std::string_view RetailInk = "#7cd4ec";
    }

    /// <summary>The parts the pages share: a unit's tile, a 'MECH BAY row, the weapon list, the sliders (MCClassicParts).</summary>
    namespace Parts
    {
        /// <summary>Release 12's palette entries (the logistics palette, lsrupm05) its parts were painted in.</summary>
        inline constexpr uint8_t TileTrack = 0x12;
        inline constexpr uint8_t BoxTrack = 0x13;
        inline constexpr uint8_t Good = 0x0b;
        inline constexpr uint8_t Fair = 0xf2;
        inline constexpr uint8_t Poor = 0xef;
        inline constexpr uint8_t FrameDark = 0x32;
        inline constexpr uint8_t FrameLight = 0x15;
        inline constexpr uint8_t SkillWell = 0x32;
        inline constexpr uint8_t SkillWellLow = 0x14;
        inline constexpr uint8_t SkillWellMid = 0x33;
        inline constexpr uint8_t TonsTop = 0xed;
        inline constexpr uint8_t TonsMid = 0xce;
        inline constexpr uint8_t TonsLow = 0xae;
        inline constexpr uint8_t PipLight = 0xcf;
        inline constexpr uint8_t PipDark = 0xee;
        inline constexpr uint8_t ExtensionEdge = 0xec;
        inline constexpr uint8_t ExtensionMid = 0x0c;
        inline constexpr uint8_t ExtensionDark = 0x54;
        inline constexpr uint8_t DragDark = 0x87;
        inline constexpr uint8_t SliderEdge = 0x35;
        inline constexpr uint8_t SliderLight = 0x1c;
        inline constexpr uint8_t SliderFill = 0x1a;
        inline constexpr uint8_t SliderShadow = 0x17;

        /// <summary>A status at or over this is good (green), over the next fair (yellow), else poor (red).</summary>
        inline constexpr float GoodStatus = 0.5f;
        inline constexpr double FairStatus = 0.2;

        /// <summary>The tile's places (release 12's PaintBlock).</summary>
        inline constexpr int NameTop = 3;
        inline constexpr int BodyLeft = 2;
        inline constexpr int BodyTop = 0xe;
        inline constexpr int BodyWidth = 0x19;
        inline constexpr int BodyHeight = 0x1e;
        inline constexpr int VehicleLeft = 0xd;
        inline constexpr int PilotLeft = 0x1c;
        inline constexpr int PilotWidth = 22;
        inline constexpr int PilotHeight = 30;
        inline constexpr int StatusLeft = 3;
        inline constexpr int StatusRight = 0x19;
        inline constexpr int StatusRows = 0xb;
        inline constexpr float StatusSpan = 23.0f;
        inline constexpr int HealthRight = 0x2f;
        inline constexpr float HealthPixels = 3.0f;
        inline constexpr float HealthLeft = 31.0f;

        /// <summary>The scroll column's arrows' heights (release 12's MCScrollPane).</summary>
        inline constexpr int TrackHeight = 5;
        inline constexpr int UpHeight = 16;
        inline constexpr int DownHeight = 15;
        inline constexpr int UpHeldHeight = 13;
        inline constexpr int DownHeldHeight = 12;
        /// <summary>Release 12's percents: a hundredth as a double and as the float it multiplied the slider by.</summary>
        inline constexpr double Hundredth = 0.01;
        inline constexpr double SliderScale = 0.01f;
        inline constexpr double Percent = 100.0;
        /// <summary>The slider's least height, in a column where the content is longer than the pane.</summary>
        inline constexpr int SliderMinHeight = 3;
        /// <summary>The slider's body: its columns' widths and colours from the left (an edge, black, a light bevel, the fill, a shadowed bevel, black, an edge), its top row's highlight and its bottom row's shadow.</summary>
        inline constexpr std::array<std::pair<int, uint8_t>, 7> SliderColumns = {{{1, SliderEdge},
                                                                                  {1, Colour::Black},
                                                                                  {1, SliderLight},
                                                                                  {7, SliderFill},
                                                                                  {1, SliderShadow},
                                                                                  {1, Colour::Black},
                                                                                  {1, SliderEdge}}};
        inline constexpr int SliderHighlightLeft = 3;
        inline constexpr int SliderHighlightWidth = 8;
        inline constexpr int SliderShadowLeft = 2;
        inline constexpr int SliderShadowWidth = 9;

        /// <summary>The weapon list's headings (release 12's weapon list): the sensors' stripe, the titles' places.</summary>
        inline constexpr uint8_t SensorStripe = 0x14;
        /// <summary>The list's foot below its last line.</summary>
        inline constexpr int ListFoot = 4;
        inline constexpr int ListTitleLeft = 1;
        inline constexpr int ListTitleTop = 2;
        /// <summary>A heading's black underline (the first three).</summary>
        inline constexpr int ListUnderlineHeight = 1;
        /// <summary>The medium, long and sensor headings' stripes and titles, down from their lines' tops by the lines' underlines before them.</summary>
        inline constexpr int MediumStripeGap = 1;
        inline constexpr int MediumTitleGap = 3;
        inline constexpr int LongStripeGap = 2;
        inline constexpr int LongTitleGap = 4;
        inline constexpr int SensorStripeGap = 3;
        inline constexpr int SensorTitleGap = 5;
        /// <summary>An entry's left, and its top's gap under its line by its list (short, medium, long); a piece of equipment's gap.</summary>
        inline constexpr int EntryLeft = 2;
        inline constexpr int ShortEntryGap = 2;
        inline constexpr int MediumEntryGap = 3;
        inline constexpr int LongEntryGap = 4;
        inline constexpr int EquipmentEntryGap = 5;

        /// <summary>The briefing box's block (release 12's MCMechRepairBlock in its briefing layout).</summary>
        inline constexpr int BaseWidth = 427;
        inline constexpr int BaseHeight = 111;
        inline constexpr int ChassisLeft = 5;
        inline constexpr int ChassisTop = 4;
        inline constexpr int ChassisWidth = 100;
        inline constexpr int ChassisHeight = 12;
        inline constexpr int SideLeft = 0xdc;
        inline constexpr int SideTop = 8;
        inline constexpr int SideWidth = 14;
        inline constexpr int SideHeight = 100;
        inline constexpr int TonnageLeft = 6;
        inline constexpr int TonnageTop = 0x12;
        inline constexpr int ButtonsLeft = 0xf8;
        inline constexpr int ItemsTop = 3;
        inline constexpr int StructureTop = 0x17;
        inline constexpr int ButtonWidth = 66;
        inline constexpr int ButtonHeight = 16;
        inline constexpr int DiagramLeft = 0x8e;
        inline constexpr int DiagramTop = 8;
        inline constexpr int DiagramWidth = 0x4b;
        inline constexpr int DiagramHeight = 100;

        /// <summary>The 'MECH BAY's 'Mech row (release 12's MCMechRepairBlock::DrawRow): what moves from the briefing layout.</summary>
        inline constexpr int RepairSideLeft = 0xd6;
        inline constexpr int RepairDiagramLeft = 0x88;
        inline constexpr int LiftedPilotLeft = 6;
        inline constexpr int LiftedPilotTop = 0x21;
        inline constexpr int LiftedPilotWidth = 96;
        inline constexpr int LiftedPilotHeight = 73;
        /// <summary>The picked row's frame (its right and bottom lines at the block's width + 1 and height - 2).</summary>
        inline constexpr int FrameRight = 0x19b;
        inline constexpr int FrameBottom = 0x6e;
        inline constexpr int RowTonsLeft = 0x15e;
        inline constexpr double RowTonsPixels = 53.0;
        /// <summary>The picked row's frame's left line (and a vehicle's).</summary>
        inline constexpr int FrameLeft = 1;

        /// <summary>A vehicle's row (release 12's MCVehicleRepairBlock::PaintRow) in the 'MECH BAY and the briefing box.</summary>
        inline constexpr int VehicleBriefingWidth = 427;
        inline constexpr int VehicleBriefingHeight = 111;
        inline constexpr int VehicleNameWidth = 120;
        inline constexpr int VehicleRepairDiagramLeft = 0x11d;
        inline constexpr int VehicleBriefingDiagramLeft = 0x124;
        inline constexpr int VehicleItemsLeft = 0x8e;
        inline constexpr int VehicleItemsTop = 0x16;
        inline constexpr int VehicleTextLeft = 6;
        inline constexpr int VehicleTonnageTop = 0x11;
        inline constexpr int VehicleSpeedTop = 0x29;
        inline constexpr int VehicleClassTop = 0x3b;
        /// <summary>The picked vehicle's frame (1 pixel inside the 'Mech row's on the right and the bottom).</summary>
        inline constexpr int VehicleFrameRight = 0x19a;
        inline constexpr int VehicleFrameBottom = 0x6d;
        /// <summary>A line of its weapons and equipment: the gap under a font's height.</summary>
        inline constexpr int VehicleItemsGap = 1;

        /// <summary>The pilot's places in the block (release 12's PaintPilot), and the status bar's.</summary>
        inline constexpr int PortraitLeft = 6;
        inline constexpr int PortraitTop = 0x26;
        inline constexpr int PortraitSize = 30;
        inline constexpr int CallsignLeft = 0x2d;
        inline constexpr int CallsignTop = 0x2a;
        inline constexpr int RankTop = 0x3c;
        inline constexpr int SkillLeft = 0x2e;
        /// <summary>The skill bars' tops, in the order of the skills drawn.</summary>
        inline constexpr std::array<int, 4> SkillBarTops = {0x4a, 0x53, 0x5c, 0x65};
        inline constexpr int PipLeft = 0xc;
        inline constexpr int PipTop = 0x22;
        inline constexpr int PipStep = 3;
        inline constexpr int StatusBarTop = 2;
        inline constexpr int StatusBarBottom = 5;
        inline constexpr int BriefingStatusLeft = 0x8e;
        inline constexpr int BriefingStatusRight = 0xd8;
        inline constexpr int RepairStatusLeft = 0x88;
        inline constexpr int RepairStatusRight = 0xd2;
        inline constexpr double StatusBarSpan = 74.0;
        inline constexpr double BriefingStatusFrom = 142.0;
        inline constexpr double RepairStatusFrom = 136.0;
        /// <summary>A skill bar's rows from its top: its body's first and last, its bottom.</summary>
        inline constexpr int SkillBodyTop = 1;
        inline constexpr int SkillBodyBottom = 2;
        inline constexpr int SkillBottomRow = 3;

        /// <summary>The battle rating's gauge (release 12's PaintBR).</summary>
        inline constexpr int RatingLeft = 0x72;
        inline constexpr int RatingTop = 5;
        inline constexpr int RatingWidth = 9;
        inline constexpr int RatingHeight = 85;
        /// <summary>The gauge's bar: its bottom line, the last row of its body, the black line over its top; its edges' columns and its body's.</summary>
        inline constexpr int RatingBottomLine = 0x58;
        inline constexpr int RatingBodyBottom = 0x57;
        inline constexpr int RatingCapLine = 0x56;
        inline constexpr int RatingEdgeLeft = 0x73;
        inline constexpr int RatingBarLeft = 0x74;
        inline constexpr int RatingBarRight = 0x78;
        inline constexpr int RatingEdgeRight = 0x79;
        /// <summary>A good pilot's red extension: its top at least this far down, else this far above the bar's bottom line.</summary>
        inline constexpr int ExtensionMinTop = 7;
        inline constexpr int ExtensionShortTop = 0x52;

        /// <summary>The three sliders' tracks and knob (release 12's PaintSlider).</summary>
        inline constexpr std::array<int, 3> SliderTops = {0x37, 0x4c, 0x61};
        inline constexpr int SliderTrackWidth = 66;
        inline constexpr int SliderTrackHeight = 9;
        inline constexpr int KnobWidth = 5;
        inline constexpr int KnobHeight = 8;
        inline constexpr int BriefingShift = 0xe;
        /// <summary>A slider's repaired parts' bar: where it begins on the track, the column before it, and its rows from the track's top (the light edge, the body's first and last, the dark edge).</summary>
        inline constexpr int SliderReachStart = 0xec;
        inline constexpr int SliderReachEdge = 0xeb;
        inline constexpr int SliderTopRow = 1;
        inline constexpr int SliderBodyFirstRow = 2;
        inline constexpr int SliderBodyLastRow = 6;
        inline constexpr int SliderBottomRow = 7;

        /// <summary>The tonnage bar (release 12's PaintTonnageBar): its rows, its fill's right from its left, and its cap's.</summary>
        inline constexpr int TonsTopRow = 9;
        inline constexpr int TonsMidFirstRow = 10;
        inline constexpr int TonsMidLastRow = 11;
        inline constexpr int TonsBottomRow = 12;
        inline constexpr int TonsBarRight = 0x35;
        inline constexpr int TonsCapRight = 0x36;
    }

    /// <summary>The inventory's rows and INVENTORY INFORMATION (MCClassicInventory).</summary>
    namespace Inventory
    {
        /// <summary>The tabs' help (release 12's strings).</summary>
        inline constexpr std::array<uint32_t, 4> TabHelp = {0x29, 0x2a, 0x2b, 0x2c};
        /// <summary>The tab's header's place and size.</summary>
        inline constexpr int HeaderLeft = 0xc4;
        inline constexpr int HeaderTop = 0x65;
        inline constexpr int HeaderWidth = 13;
        inline constexpr int HeaderHeight = 281;
        /// <summary>Port-only: the header's rows between its tabs' words left out over TRADE's button's.</summary>
        inline constexpr std::array<MCFold, 6> HeaderFolds = {
            {{42, 3}, {50, 3}, {133, 3}, {143, 3}, {213, 3}, {273, 3}}};
        static_assert(RowsOf(HeaderFolds) == Campaign::ButtonStep);
        /// <summary>INVENTORY INFORMATION's box's place and size.</summary>
        inline constexpr int InfoLeft = 2;
        inline constexpr int InfoTop = 0x18a;
        inline constexpr int InfoWidth = 207;
        inline constexpr int InfoHeight = 84;
        /// <summary>
        /// Port-only: the pages' pictures' bar's row on a wide stage (the pictures the screen's size): its slice under the
        /// ticker (the left column's), and its metal's between the right part's label and RP (repeated across what the
        /// right part's larger drawing past 16:9 takes).
        /// </summary>
        inline constexpr MCPainter::MCStretch TickerSlice{.SliceLeft = 100, .SliceWidth = 40};
        inline constexpr MCPainter::MCStretch LabelSlice{.SliceLeft = 400, .SliceWidth = 40};
        /// <summary>
        /// Port-only (the user's, 17 Dec): their pieces where the bar is the page's own, without HD art or with an earlier
        /// pack's (with today's the bar's one strip, <see cref="BarStrip"/>, lies over it): the bar's edge along the ticker,
        /// and its metal to RP.
        /// </summary>
        inline constexpr MCPainter::MCBand TickerBand{.Bottom = Screen::PaneTop,
                                                      .SliceLeft = TickerSlice.SliceLeft,
                                                      .SliceWidth = TickerSlice.SliceWidth,
                                                      .Piece = "art/wide_lspbk00_0.png",
                                                      .Through = 209};
        inline constexpr MCPainter::MCBand LabelBand{.Bottom = Screen::PaneTop,
                                                     .SliceLeft = LabelSlice.SliceLeft,
                                                     .SliceWidth = LabelSlice.SliceWidth,
                                                     .Piece = "art/wide_bar.png",
                                                     .Through = 490,
                                                     .Key = BarStrip::LabelKey};
        /// <summary>
        /// Port-only: INVENTORY INFORMATION's box's slice right of its words (the page's well's), repeated across a wide
        /// stage's extra width.
        /// </summary>
        inline constexpr MCPainter::MCBand InfoBand{.Bottom = InfoHeight,
                                                    .SliceLeft = InventoryList::PageBands.back().SliceLeft - InfoLeft,
                                                    .SliceWidth = InventoryList::PageBands.back().SliceWidth};

        /// <summary>
        /// Port-only (the user's, 9 Dec): the box's stone across a wide stage's extra width, never repeating (the menus'
        /// granite with HD art, tools/upscale/info_stone.py; without, and with an earlier pack's, the box's own stone grown
        /// on, wide_1998.py), not its slice repeated: from <see cref="StoneFeather"/> pixels before where its right edge's
        /// bevel starts, the granite fading in over them, the box's edge after it. Past the art's width the slice repeats.
        /// </summary>
        inline constexpr std::string_view StoneArt = "art/info_stone.png";
        /// <summary>
        /// Port-only (the user's, 13 Dec): retail's boxes (lsciim, lsciip, lsciic, lsciiv, by tab), which the stone is cut
        /// from: a fan campaign's box draws its own (MCRmlArt's WideScheme, keyed by its band's top, 0), else its own
        /// slices.
        /// </summary>
        inline constexpr std::array<MCRmlArt::MCRetailPage, 4> RetailInfoPictures = {
            {{.Pixels = 0xabe078bbcf81b097, .HdCopy = 0x1cc7a10a0658b21f, .EarlierHdCopy = 0x43a004f925f7af28},
             {.Pixels = 0xbafbe6b25c5957d6, .HdCopy = 0x43b9c04c5ac2a59b, .EarlierHdCopy = 0xf9813b7b4c13cbfa},
             {.Pixels = 0x2d01bb953717a623, .HdCopy = 0xba0282c2b48a83ea, .EarlierHdCopy = 0xe04ddb1805a97690},
             {.Pixels = 0xe48b823e2c655c1b, .HdCopy = 0x6648b9ec11acd136, .EarlierHdCopy = 0xd402a41b3ad15fa6}}};
        inline constexpr int StoneWidth = 720;
        inline constexpr int StoneFeather = 8;
        inline constexpr int StoneAt = 204;

        /// <summary>A row's art's size.</summary>
        inline constexpr int RowArtWidth = 171;
        inline constexpr int RowArtHeight = 43;
        /// <summary>
        /// Port-only: a row's art's slice right of its words, alike all the way across (each kind's, green, red and greyed
        /// too), repeated across a wide stage's extra width.
        /// </summary>
        inline constexpr int RowSliceLeft = 150;
        inline constexpr int RowSliceWidth = 10;
        inline constexpr int SquareLeft = 3;
        inline constexpr int SquareTop = 2;
        inline constexpr int NameLeft = 0x26;
        inline constexpr int NameTop = 7;
        inline constexpr int LineTop = 0x15;
        inline constexpr int CountLeft = 0x67;

        /// <summary>A row's diagram: its keyed view (0x1c x 0x1e at (5, 2)), the outline's place in it, the rating bar.</summary>
        inline constexpr int DiagramLeft = 5;
        inline constexpr int DiagramTop = 2;
        inline constexpr int DiagramWidth = 0x1c;
        inline constexpr int DiagramHeight = 0x1e;
        inline constexpr int MechOutlineLeft = 2;

        /// <summary>A clan component's mark in its range's colour: each column's top row (to row 8).</summary>
        inline constexpr std::array<std::pair<int, int>, 5> ClanMark = {{{5, 7}, {6, 5}, {7, 4}, {8, 5}, {9, 7}}};
        inline constexpr int ClanMarkBottom = 8;

        /// <summary>INVENTORY INFORMATION's details (release 12's DrawMechInfo and its kin), on the screen.</summary>
        inline constexpr int DetailsSquareLeft = 9;
        inline constexpr int DetailsSquareTop = 0x191;
        inline constexpr int DetailsLeft = 0x53;
        inline constexpr int DetailsRight = 0xa8;
        inline constexpr int VehicleArmorLeft = 0xa9;
        inline constexpr std::array<int, 3> DetailsRows = {0x193, 0x19c, 0x1a5};
        inline constexpr int DescriptionLeft = 8;
        inline constexpr int DescriptionTop = 0x1b3;
        inline constexpr int DescriptionWidth = 0xc3;
        inline constexpr int ComponentDescriptionWidth = 0xc5;
        inline constexpr int DescriptionHeight = 0x26;
        inline constexpr int PilotSkillLeft = 0x56;
        inline constexpr std::array<std::pair<size_t, int>, 4> PilotSkills = {
            {{3, 0x192}, {0, 0x19b}, {1, 0x1a4}, {2, 0x1ad}}};
        inline constexpr int PortraitLeft = 9;
        inline constexpr int PortraitTop = 0x196;
        inline constexpr int RankLeft = 0x9c;
        inline constexpr int RankTop = 0x19a;
        inline constexpr int PipLeft = 0xf;
        inline constexpr int PipTop = 0x192;
        inline constexpr int PilotDescriptionLeft = 7;
        inline constexpr int PilotDescriptionTop = 0x1b8;
        inline constexpr int PilotDescriptionHeight = 0x22;

        /// <summary>The icon carried (release 12's MCDragIcon from an inventory row): the row's (2, 1) at its corner.</summary>
        inline constexpr int IconFromRowX = 2;
        inline constexpr int IconFromRowY = 1;
    }

    /// <summary>
    /// Port-only (co-op's TRADE in CLASSIC, logistics/MCTradeClassic; the workspace's SPEC-coop.md): one table on the black
    /// of PURCHASING's picture's right part, in 1998's places there (x 210 to 640), and under it the other's list in
    /// BRIEFING's READY AREA's well, as wide as the right part.
    /// </summary>
    namespace Trade
    {
        /// <summary>
        /// The right part drawn no larger than this (21:9's), wider windows' too: the other's list, under the table, keeps two
        /// rows (PURCHASING's and the 'MECH BAY's right parts are lists from their tops, and may lose more).
        /// </summary>
        inline constexpr double MostPaneScale = 1.35;

        /// <summary>The palette's entries round a slot (a row's square's teal) and round a number.</summary>
        inline constexpr uint8_t SlotEdge = 0xe7;
        inline constexpr uint8_t NumberEdge = 0x36;

        /// <summary>The labels' left, TRADE WITH's row and its names' buttons, ComStar's last at the right.</summary>
        inline constexpr int LabelLeft = 222;
        inline constexpr int WithTop = 29;
        inline constexpr int NamesLeft = 276;
        inline constexpr int NamesTop = 24;
        inline constexpr int NamesStep = 68;
        inline constexpr int NameWidth = 67;
        inline constexpr int NameHeight = 18;
        inline constexpr int ComStarLeft = 560;

        /// <summary>YOU GIVE and YOU GET: their strips, their slots under them (more than three scroll), their RP.</summary>
        inline constexpr std::array<int, 2> SideLefts = {219, 426};
        inline constexpr int SideWidth = 201;
        inline constexpr int StripTop = 47;
        inline constexpr int StripHeight = 14;
        inline constexpr int SlotsTop = 64;
        inline constexpr int SlotStep = 36;
        inline constexpr int SlotHeight = 35;
        inline constexpr int SlotsShown = 3;
        inline constexpr int SlotsHeight = SlotsShown * SlotStep;
        /// <summary>A slot's width with its side's column shown, and the row in a slot: 1998's, its square on the slot's edge.</summary>
        inline constexpr int NarrowSlotWidth = SideWidth - Scroll::SliderWidth - 1;
        inline constexpr int RowInSlot = -1;

        /// <summary>A number's box, its figures' right and top in it, and its arrows right of it (the purchase window's).</summary>
        inline constexpr int NumberWidth = 50;
        inline constexpr int NumberHeight = 17;
        inline constexpr int FiguresRight = NumberWidth - 4;
        inline constexpr int FiguresTop = 5;
        inline constexpr int ArrowsLeft = NumberWidth + 2;
        inline constexpr int UpTop = 1;
        inline constexpr int DownTop = 9;
        inline constexpr int PointsTop = 178;
        inline constexpr int PointsLabel = 3;
        inline constexpr int PointsBox = 20;

        /// <summary>RP REMAINING and the other's RP (or WAITING FOR), their figures' right.</summary>
        inline constexpr int RemainingTop = 217;
        inline constexpr int TheirPointsTop = 228;
        inline constexpr int WaitingTop = 223;
        inline constexpr int RemainingRight = 334;

        /// <summary>The metal buttons (BEGIN MISSION's height), their row on the table and on ComStar's counter.</summary>
        inline constexpr int ButtonHeight = 19;
        inline constexpr int ButtonsTop = 219;
        inline constexpr int ComStarButtonsTop = 95;
        /// <summary>Their lefts and widths: the main one's, the one's beside it, CLEAR's and LEASE's narrower.</summary>
        inline constexpr int MainLeft = 540;
        inline constexpr int MainWidth = 87;
        inline constexpr int OtherLeft = 454;
        inline constexpr int OtherWidth = 80;
        inline constexpr int ClearLeft = 467;
        inline constexpr int LeaseLeft = 542;
        inline constexpr int ShortWidth = 67;

        /// <summary>ComStar's counter: its rows, their figures' left.</summary>
        inline constexpr int OwedTop = 57;
        inline constexpr int InterestTop = 70;
        inline constexpr int AmountTop = 84;
        inline constexpr int CounterLeft = 298;

        /// <summary>
        /// The other's list's well: its top under the table and under ComStar's counter, its header's words' place and its
        /// list's top from it, the list's bottom from the page's.
        /// </summary>
        inline constexpr int WellTop = 252;
        inline constexpr int ComStarWellTop = 125;
        inline constexpr int HeaderLeft = 220;
        inline constexpr int HeaderDown = 3;
        inline constexpr int HeaderWidth = 400;
        inline constexpr int ListLeft = 217;
        inline constexpr int ListDown = 19;
        inline constexpr int ListUp = 8;
        inline constexpr int ListWidth = 415;
        inline constexpr int ListContentWidth = ListWidth - Scroll::SliderWidth;
        /// <summary>The well's black round the list: over it, under it and at its right.</summary>
        inline constexpr int ListEdge = 1;
        /// <summary>Its rows, two across: 1998's as much wider, their steps, their rows' height (less the art's black).</summary>
        inline constexpr int Columns = 2;
        inline constexpr int ColumnStep = 198;
        inline constexpr int RowStep = 39;
        inline constexpr int RowHeight = 34;
        inline constexpr int RowWidth = 196;
        /// <summary>ComStar's one row, across the list: its price's right and top, its button.</summary>
        inline constexpr int LeaseRowWidth = 398;
        inline constexpr int LeaseCostRight = 527;
        inline constexpr int LeaseCostTop = 158;
        inline constexpr int LeaseTop = 151;

        /// <summary>
        /// The well is READY AREA's, BRIEFING's picture's (<see cref="Campaign::Bands"/>' last two), made as wide as the right
        /// part: its header's rows, the rows of its list's repeated for its height, its foot's.
        /// </summary>
        inline constexpr std::array<MCPainter::MCBand, 2> WellBands = {Campaign::Bands[4], Campaign::Bands[5]};
        inline constexpr int WellPictureWidth = 211;
        inline constexpr int WellHeaderRow = 331;
        inline constexpr int WellListRow = 345;
        inline constexpr int WellRepeatRow = 350;
        inline constexpr int WellFootRow = 470;
        /// <summary>
        /// Its own words in its header, READY AREA (without the strip's black edges): the colour the campaign letters them
        /// in is the header's.
        /// </summary>
        inline constexpr MCRmlArt::MCZone WellWords{.Left = 10, .Top = WellHeaderRow + 1, .Width = 60, .Height = 12};
        /// <summary>
        /// The header's metal is drawn this much further left, past its left edge's line: its READY AREA's words cut away.
        /// </summary>
        inline constexpr int WellWordsWidth = 72;
        inline constexpr int WellEdgeWidth = 2;
    }

    /// <summary>The room (MCRoomClassic).</summary>
    namespace Room
    {
        /// <summary>Release 12's chat history: its picture 171 wide and 100000 / 171 rows, its bottom 222 rows shown.</summary>
        inline constexpr int32_t HistoryWidth = 171;
        inline constexpr int32_t HistoryShown = 222;

        /// <summary>MULTIPLAYER CHAT's tab's blink behind MATCH OPTIONS: a half second each way.</summary>
        inline constexpr uint32_t BlinkMs = 500;

        /// <summary>Release 12's RP spinners: the first repeat's wait and the repeats' (MCLogSpinnerButton).</summary>
        inline constexpr uint32_t SpinFirstMs = 500;
        inline constexpr uint32_t SpinRepeatMs = 100;

        /// <summary>The update and start-waits line: its box's left and width, and the room left at the box's edges.</summary>
        inline constexpr int32_t FootLineLeft = 237;
        inline constexpr int32_t FootLineWidth = 216;
        inline constexpr int32_t FootLineInside = FootLineWidth - 2;

        /// <summary>The most lines of the map's description its box shows (11 at a 12-pixel pitch).</summary>
        inline constexpr size_t DescriptionLines = 11;

        /// <summary>
        /// Release 12's chat box (MCLogChatInput) at (8, 299) (MCClassicMatch::MCChatBox). The RP boxes' (MCLogTextObject)
        /// caret a pixel after their figure, flipped every 530 ms from when its box took the keys, hidden by each key.
        /// </summary>
        inline constexpr int32_t BoxLeft = 8;
        inline constexpr int32_t BoxTop = 299;
        inline constexpr std::array<int32_t, 2> PointsLeft = {271, 465};

        /// <summary>The chat scroll bar's rail in the chat window: its 13 x 5 tile from under the up arrow to the down's
        /// foot (release 12's MCScrollPane).</summary>
        inline constexpr int32_t RailTop = 7;
        inline constexpr int32_t RailBottom = 222;
        inline constexpr int32_t RailTile = 5;

        /// <summary>Release 12's MATCH OPTIONS list (MCRoomClassic's MCOptionList): its places, sizes and colours.</summary>
        namespace OptionList
        {
            inline constexpr int32_t Left = 2;
            inline constexpr int32_t Top = 0x42;
            inline constexpr int32_t Width = 0xbf;
            inline constexpr int32_t Height = 0x10a;
            inline constexpr int32_t RowHeight = 22;
            inline constexpr int32_t LinesPerRow = 2;
            inline constexpr int32_t LineHeight = RowHeight / LinesPerRow;
            inline constexpr int32_t TitleTop = 4;
            inline constexpr int32_t TitleLineY = 14;
            inline constexpr int32_t RowsTop = 16;
            inline constexpr int32_t StatusHeight = 16;
            inline constexpr int32_t StatusTextOffset = 5;
            inline constexpr int32_t ScrollBarWidth = 9;
            inline constexpr int32_t TextOffset = 2;
            inline constexpr int32_t HeadingLeft = 6;
            inline constexpr int32_t NameLeft = 14;
            inline constexpr int32_t BoxTextLeft = 4;
            inline constexpr int32_t MinThumbHeight = 8;
            inline constexpr int32_t SettingWidth = 64;
            inline constexpr int32_t SettingGap = 8;
            inline constexpr int32_t ScrollBarLeft = Width - 1 - ScrollBarWidth;
            inline constexpr int32_t SettingLeft = ScrollBarLeft - SettingGap - SettingWidth;
            inline constexpr int32_t NameWidth = SettingLeft - SettingGap - NameLeft;
            inline constexpr int32_t LineWidth = ScrollBarLeft - SettingGap / 2 - NameLeft;
            inline constexpr int32_t VisibleRows = (Height - RowsTop - StatusHeight) / RowHeight;
            inline constexpr int32_t TrackHeight = VisibleRows * RowHeight;
        }

        // ---- The room's document (room.rml, room.rcss): the places and colours only it has ----

        /// <summary>
        /// Port-only: the room's picture's bands, top to bottom, for a stage wider than 640 (its left column taking the
        /// extra width, as BRIEFING's): the bar under the ticker, the buttons' black, COMMUNICATIONS' metal, the chat's
        /// black, PLAYER LIST's metal and the list's black.
        /// </summary>
        inline constexpr std::array<MCPainter::MCBand, 6> Bands = {
            {{0, 15, 100, 40, "art/wide_ses_bk00_0.png", 202},
             {15, 53, 100, 40},
             {53, 64, 160, 40, "art/wide_ses_bk00_53.png", 202, 2, {}, Screen::HeaderFrame},
             {64, 332, 100, 60, "art/wide_ses_bk00_64.png", 179},
             {332, 344, 160, 40, "art/wide_ses_bk00_332.png", 200, 2, {}, Screen::HeaderFrame},
             {344, 480, 100, 60, "art/wide_ses_bk00_344.png", 199}}};
        /// <summary>
        /// Port-only: retail's room picture (ses_bk00), which <see cref="Bands"/>' pieces are cut from: another (a fan
        /// campaign's, or a copy of this one no release's pack has) draws its own (MCRmlArt's WideScheme).
        /// </summary>
        inline constexpr MCRmlArt::MCRetailPage RetailPicture{
            .Pixels = 0x258a2ae1874eb31a, .HdCopy = 0xe4b434f536e5d542, .EarlierHdCopy = 0xa6f60dc51e45ae5b};

        /// <summary>LOAD MAP and BEGIN PLANNING's buttons.</summary>
        inline constexpr int32_t LoadMapLeft = 263;
        inline constexpr int32_t LoadMapTop = 209;
        inline constexpr int32_t LoadMapWidth = 94;
        inline constexpr int32_t LoadMapHeight = 19;
        inline constexpr int32_t BeginLeft = 478;
        inline constexpr int32_t BeginTop = 436;
        inline constexpr int32_t BeginWidth = 122;
        inline constexpr int32_t BeginHeight = 19;

        /// <summary>
        /// Port-only: a co-op campaign's SEATS, over both teams' panels: its place, its title's height and a seat's (three
        /// seats at most).
        /// </summary>
        inline constexpr int32_t SeatsLeft = 237;
        inline constexpr int32_t SeatsTop = 264;
        inline constexpr int32_t SeatsWidth = 376;
        inline constexpr int32_t SeatsHeight = 148;
        inline constexpr int32_t SeatsHead = 21;
        inline constexpr int32_t SeatsRow = 42;

        /// <summary>
        /// Port-only: the sizes of what 0.7.3's room never had (its buttons and their letters, a co-op room's seats, its
        /// players not in one and its orders), in its pixels.
        /// </summary>
        namespace Added
        {
            inline constexpr int32_t Line = 1;
            inline constexpr int32_t Gap = 2;
            inline constexpr int32_t GapWide = 4;
            inline constexpr int32_t Pad = 5;
            inline constexpr int32_t PadWide = 6;
            inline constexpr int32_t LoadMapRaisedTop = 198;
            inline constexpr int32_t ChooseCampaignTop = 218;
            inline constexpr int32_t LetInWidth = 120;
            inline constexpr int32_t PlateHeight = 17;
            inline constexpr int32_t PlateSize = 14;
            inline constexpr int32_t SmallPlateHeight = 13;
            inline constexpr int32_t SmallPlateSize = 11;
            inline constexpr int32_t WaitBarLeft = 20;
            inline constexpr int32_t WaitGap = 3;
            inline constexpr int32_t NoteHeight = 14;
            inline constexpr int32_t OrdersLine = 10;
            inline constexpr int32_t OrdersBarWidth = 9;
            inline constexpr int32_t OrdersThumbHeight = 12;
            inline constexpr int32_t SeatsTitleHeight = 19;
            inline constexpr int32_t SeatsTitleSize = 15;
            inline constexpr int32_t SeatHeight = 38;
            inline constexpr int32_t SeatInside = 36;
            inline constexpr int32_t SeatNumberWidth = 22;
            inline constexpr int32_t SeatNumberSize = 18;
            inline constexpr int32_t SeatCardLeft = 25;
            inline constexpr int32_t SeatFactsTop = 22;
            inline constexpr int32_t SeatSideTop = 10;
            inline constexpr int32_t SeatSideHeight = 16;
            inline constexpr int32_t SeatButtonWidth = 44;
            inline constexpr int32_t SeatButtonHeight = 14;
            inline constexpr int32_t SeatButtonSize = 12;
            inline constexpr int32_t MissionNameWidth = 126;
        }

        /// <summary>The PLAYER LIST's well, a bar of its height under each name on no team, and the names' place.</summary>
        inline constexpr int32_t PoolWellLeft = 31;
        inline constexpr int32_t PoolWellTop = 354;
        inline constexpr int32_t PoolWellWidth = 168;
        inline constexpr int32_t PoolWellHeight = 114;
        inline constexpr int32_t PoolBarTop = PoolWellTop + 1;
        inline constexpr int32_t PoolBarHeight = 14;
        inline constexpr int32_t PoolStep = 20;
        inline constexpr uint8_t PoolBarColour = 0x12;
        inline constexpr int32_t PoolNameLeft = 11;
        inline constexpr int32_t PoolNameTop = 354;

        /// <summary>The map's box, its picture stretched over it.</summary>
        inline constexpr int32_t MapLeft = 244;
        inline constexpr int32_t MapTop = 51;
        inline constexpr int32_t MapWidth = 132;
        inline constexpr int32_t MapHeight = 132;

        /// <summary>
        /// The chat's and MATCH OPTIONS' tabs: the front one's top (the blink's too), the one behind's top and height, and
        /// the mouse zones over both, a few pixels wider than the art.
        /// </summary>
        inline constexpr int32_t TabsTop = 65;
        inline constexpr int32_t TabBehindTop = 187;
        inline constexpr int32_t TabBehindHeight = 109;
        inline constexpr int32_t TabZoneLeft = 194;
        inline constexpr int32_t TabZoneWidth = 16;
        inline constexpr int32_t TabZoneTop = 67;
        inline constexpr int32_t TabZoneHeight = 120;

        /// <summary>The mission's name, the map's name and the time limit.</summary>
        inline constexpr int32_t InfoLeft = 384;
        inline constexpr int32_t InfoTop = 199;
        inline constexpr int32_t InfoMapTop = 227;
        inline constexpr int32_t InfoTimeLeft = 526;

        /// <summary>The update and start-waits line: its top, height, border, edge colour, and where the text sits in it.</summary>
        inline constexpr int32_t FootLineTop = 436;
        inline constexpr int32_t FootLineHeight = 17;
        inline constexpr int32_t FootLineBorder = 1;
        inline constexpr uint8_t FootLineEdge = 0x18;
        inline constexpr int32_t UpdateTextTop = 4;
        inline constexpr uint8_t UpdateTextColour = 0xac;
        inline constexpr int32_t WaitsTextTop = 441;

        /// <summary>Each team's points per player: the figure's lefts and top.</summary>
        inline constexpr std::array<int32_t, 2> EachLeft = {343, 537};
        inline constexpr int32_t EachTop = 389;

        /// <summary>The map's description's box, and its lines' inset and pitch.</summary>
        inline constexpr int32_t DescriptionLeft = 383;
        inline constexpr int32_t DescriptionTop = 53;
        inline constexpr int32_t DescriptionWidth = 220;
        inline constexpr int32_t DescriptionHeight = 130;
        inline constexpr int32_t DescriptionInset = 2;
        inline constexpr int32_t DescriptionPitch = 12;

        /// <summary>
        /// The RP boxes (their lefts are PointsLeft): the black ground's top and size, its figure a pixel in, the box that
        /// takes the keys a pixel less each way, and the RP spinners (9 x 7) left of each box, the up arrow over the down.
        /// </summary>
        inline constexpr int32_t PointsFillTop = 388;
        inline constexpr int32_t PointsFillWidth = 66;
        inline constexpr int32_t PointsFillHeight = 14;
        inline constexpr int32_t PointsInset = 1;
        inline constexpr int32_t PointsTextTop = PointsFillTop + PointsInset;
        inline constexpr int32_t PointsKeysWidth = PointsFillWidth - PointsInset;
        inline constexpr int32_t PointsKeysHeight = PointsFillHeight - PointsInset;
        inline constexpr int32_t SpinWidth = 9;
        inline constexpr int32_t SpinHeight = 7;
        inline constexpr std::array<int32_t, 2> SpinLeft = {258, 452};
        inline constexpr int32_t SpinUpTop = 387;
        inline constexpr int32_t SpinDownTop = 395;

        /// <summary>
        /// The tech base toggles (39 x 14 in one row of the teams' columns): their top, size and lefts, IS then CLAN of each
        /// team. Port-only (Redux HD): ALL before them, a pixel over IS as IS is over CLAN.
        /// </summary>
        inline constexpr int32_t TechTop = 268;
        inline constexpr int32_t TechWidth = 39;
        inline constexpr int32_t TechHeight = 14;
        inline constexpr std::array<int32_t, 2> TechAllLeft = {301, 495};
        inline constexpr std::array<int32_t, 2> TechIsLeft = {339, 533};
        inline constexpr std::array<int32_t, 2> TechClanLeft = {377, 571};

        /// <summary>
        /// A team's three places (a name dropped on one takes it): each team's left, the first row's top, the rows' step,
        /// the places' size (the last row's a pixel less each way) and the names' inset in them.
        /// </summary>
        inline constexpr std::array<int32_t, 2> TeamPlaceLeft = {247, 441};
        inline constexpr int32_t TeamPlaceTop = 306;
        inline constexpr int32_t TeamPlaceStep = 22;
        inline constexpr int32_t TeamPlaceWidth = 162;
        inline constexpr int32_t TeamPlaceHeight = 18;
        inline constexpr int32_t TeamLastLess = 1;
        inline constexpr int32_t TeamNameInset = 1;

        /// <summary>A player's name: its size, its number's picture's place and size, and the text's place in it.</summary>
        inline constexpr int32_t PlayerNameWidth = 160;
        inline constexpr int32_t PlayerNameHeight = 16;
        inline constexpr int32_t PlayerNumberLeft = 1;
        inline constexpr int32_t PlayerNumberTop = 1;
        inline constexpr int32_t PlayerNumberWidth = 19;
        inline constexpr int32_t PlayerNumberHeight = 14;
        inline constexpr int32_t PlayerTextLeft = 27;
        inline constexpr int32_t PlayerTextTop = 2;

        /// <summary>
        /// The chat window's parts (it stands at OptionList's place): its history 6 in, the scroll bar at the history's right
        /// (its column Scroll::SliderWidth wide, as high as the history), the slider's top and height in the column, and the
        /// caret's height (a row, its gap and a pixel).
        /// </summary>
        inline constexpr int32_t HistoryLeft = Campaign::ChatInset;
        inline constexpr int32_t HistoryTop = Campaign::ChatInset;
        inline constexpr int32_t ScrollLeft = HistoryLeft + HistoryWidth;
        inline constexpr int32_t SliderTop = 139;
        inline constexpr int32_t SliderHeight = 72;
        inline constexpr int32_t SliderLine = 1;
        inline constexpr int32_t ChatCaretHeight = 12;

        /// <summary>The slider's columns' lefts, by Parts::SliderColumns: each right of the one before.</summary>
        inline constexpr std::array<int32_t, Parts::SliderColumns.size()> SliderColumnLeft = []
        {
            std::array<int32_t, Parts::SliderColumns.size()> lefts{};
            int32_t left = ScrollLeft;

            for (size_t column = 0; column < lefts.size(); ++column)
            {
                lefts[column] = left;
                left += Parts::SliderColumns[column].first;
            }

            return lefts;
        }();
    }

    // ---- The documents' tokens ----

    /// <summary>
    /// The game's bitmap fonts' heights, a line each (ui/classic's t8, t10 and t12 letters: mc-white, mc-white10,
    /// mc-white12 and their kin).
    /// </summary>
    namespace Letters
    {
        inline constexpr int LettersHeight8 = 8;
        inline constexpr int LettersHeight10 = 10;
        inline constexpr int LettersHeight12 = 12;
    }

    /// <summary>
    /// The mission's results (release 12's MCMissionResultsScreen; mission/MCResultsClassic): its panel on the screen, and
    /// the rest in the panel's pixels. Port-only: what 0.7.3 never had, in its look (a second button, the players' tabs,
    /// the line of the others' choices, the switch to MODERN).
    /// </summary>
    namespace Results
    {
        inline constexpr int PanelLeft = 0x28;
        inline constexpr int PanelTop = 0xf;
        inline constexpr int PanelWidth = 0x230;
        inline constexpr int PanelHeight = 0x1bc;
        /// <summary>The bar that says how the mission went, and in it (in its own pixels) RP EARNED's words and box.</summary>
        inline constexpr int TitleLeft = 4;
        inline constexpr int TitleTop = 4;
        inline constexpr int TitleWidth = 552;
        inline constexpr int TitleHeight = 22;
        inline constexpr int EarnedFrom = 252;
        inline constexpr int EarnedTo = 390;
        /// <summary>
        /// Port-only: RP EARNED moved this far left where a second button (co-op's NEXT MISSION) takes its place: it and
        /// the bare metal before it change places, so nothing of the bar shows twice.
        /// </summary>
        inline constexpr int EarnedMoves = 64;
        inline constexpr int PointsLeft = 0x149;
        inline constexpr int PointsTop = 9;
        inline constexpr int PointsWidth = 0x185 - PointsLeft + 1;
        inline constexpr int PointsHeight = 0x14 - PointsTop + 1;
        inline constexpr int PointsInset = 1;

        /// <summary>The ways on, at the bar's right end; Port-only, the second left of the first.</summary>
        inline constexpr int ButtonTop = 6;
        inline constexpr int ButtonWidth = 0x6b;
        inline constexpr int ButtonHeight = 0x12;
        inline constexpr int ButtonGap = 6;
        inline constexpr int MoveOnLeft = 0x1bc;
        inline constexpr int RematchLeft = MoveOnLeft - ButtonGap - ButtonWidth;
        inline constexpr int RetryWidth = 126;
        inline constexpr int RetryLeft = MoveOnLeft - ButtonGap - RetryWidth;

        /// <summary>The battle's five numbers: a campaign's and a match's.</summary>
        inline constexpr int NumbersLeft = 0xcc;
        inline constexpr std::array<int, 5> NumbersTop = {0x33, 0x40, 0x4d, 0x5a, 0x67};
        inline constexpr std::array<int, 5> MatchNumbersTop = {0x64, 0x70, 0x7c, 0x88, 0x94};

        /// <summary>The objectives: the first's top (a match's in its own box), a mark, a name, its RP, the headings.</summary>
        inline constexpr int ObjectivesTop = 0x92;
        inline constexpr int MatchObjectivesTop = 0x11d;
        inline constexpr int MarkLeft = 0xb;
        inline constexpr int MarkSize = 7;
        inline constexpr int MarkUp = 1;
        inline constexpr int NameLeft = 0x17;
        inline constexpr int WorthLeft = 0x1d;
        inline constexpr int HeadLeft = 0xf;
        inline constexpr int LineStep = 10;
        inline constexpr int BareStep = 0xd;
        inline constexpr int SecondaryStep = 0xe;
        inline constexpr int BonusStep = 0xb;
        /// <summary>Port-only: a name wider than its box goes on under itself (0.7.3 wrote it past the box).</summary>
        inline constexpr int NameWidth = 190;
        inline constexpr int WrappedStep = 9;

        /// <summary>The salvage's text box, its lines, and its scroll column: the arrows held, the slider.</summary>
        inline constexpr int SalvageLeft = 10;
        inline constexpr int SalvageTop = 0x15b;
        inline constexpr int SalvageWidth = 0xc4;
        inline constexpr int SalvageHeight = 0x59;
        inline constexpr int SalvageInset = 2;
        inline constexpr int SalvageStep = Letters::LettersHeight8 + 2;
        inline constexpr int ColumnLeft = 0xcf;
        inline constexpr int ColumnWidth = 0xb;
        inline constexpr int DownArrowTop = 0x1a7;
        inline constexpr int ArrowPicture = 13;
        inline constexpr int SliderLeft = SalvageLeft + SalvageWidth + 2;
        inline constexpr int SliderWidth = 9;
        inline constexpr uint8_t SliderFace = 0x1a;
        inline constexpr uint8_t SliderLit = 0x1f;
        inline constexpr uint8_t SliderShaded = 0x16;

        /// <summary>The twelve pilots' boxes: two columns of six; in one, its line, its skills' bars and its card.</summary>
        inline constexpr int BoxCount = 12;
        inline constexpr int BoxesDown = 6;
        inline constexpr std::array<int, 2> BoxLeft = {0xe8, 0x18a};
        inline constexpr int BoxTop = 0x2c;
        inline constexpr int BoxStep = 0x42;
        inline constexpr int StatusLeft = 3;
        inline constexpr int StatusTop = 3;
        inline constexpr int OwnerTop = 2;
        inline constexpr int RankLeft = 0x39;
        inline constexpr int KillsLeft = 0x8c;
        /// <summary>A match's box's commander's name: up to KILLS's word in the box's art.</summary>
        inline constexpr int OwnerWidth = 0x6b;
        inline constexpr int SkillsLeft = 0x62;
        inline constexpr int SkillsTop = 0x16;
        inline constexpr int SkillStep = 9;
        inline constexpr int SkillRows = 4;
        inline constexpr int SkillPixels = 55;
        /// <summary>A skill's gain: its lit edge, its body, its shaded edge and end.</summary>
        inline constexpr uint8_t GainLight = 0xa3;
        inline constexpr uint8_t GainMid = 0xf2;
        inline constexpr uint8_t GainDark = 0xf1;

        /// <summary>
        /// A unit's card: the battle's (iface/MCFriendlyMechIcon), its frame left out: in the card's pixels, its name's
        /// plate, its condition's bar (a 'Mech's and a vehicle's), its diagram, its pilot.
        /// </summary>
        inline constexpr int CardLeft = 4;
        inline constexpr int CardTop = 0x10;
        inline constexpr int CardFrame = 2;
        inline constexpr int PlateWidth = 0x30;
        inline constexpr int PlateHeight = 8;
        inline constexpr int PlateTextLeft = 5;
        inline constexpr int PlateTextTop = 3;
        inline constexpr int BarTop = 0xb;
        inline constexpr int BarRows = 2;
        inline constexpr int MechBarWell = 0x1a;
        inline constexpr int VehicleBarWell = 0x2d;
        inline constexpr int MechBarLeft = 2;
        inline constexpr int VehicleBarLeft = 0xd;
        inline constexpr float BarPixels = 25.0f;
        inline constexpr int BarLeast = 3;
        inline constexpr float BarSeen = 0.001f;
        inline constexpr float GoodFrom = 0.5f;
        inline constexpr float FairPast = 0.2f;
        inline constexpr uint8_t GoodBar = 0x0e;
        inline constexpr uint8_t FairBar = 0xf2;
        inline constexpr uint8_t PoorBar = 0xef;
        inline constexpr int MechDiagramLeft = 2;
        inline constexpr int VehicleDiagramLeft = 0xe;
        inline constexpr int DiagramTop = 0xe;
        inline constexpr int HealthRight = 0x30;
        inline constexpr float HealthFrom = 47.0f;
        inline constexpr float HealthAWound = 3.0f;
        inline constexpr int HealthRows = 3;
        inline constexpr int FaceLeft = 0x1c;
        inline constexpr int FaceTop = 0xe;
        inline constexpr int FaceWidth = 22;
        inline constexpr int FaceHeight = 30;
        /// <summary>Port-only: the plate of a unit in no lance here (another player's).</summary>
        inline constexpr uint8_t NoLancePlate = 0x12;

        /// <summary>A match's: its best pilot, its time, its commanders by kills.</summary>
        inline constexpr int BestCardLeft = 0xb;
        inline constexpr int BestCardTop = 0x2f;
        inline constexpr int BestLeft = 0x70;
        inline constexpr int BestNameTop = 0x40;
        inline constexpr int BestSideTop = 0x4d;
        inline constexpr int BestKillsLeft = 0xca;
        inline constexpr int NameCut = 0x68;
        inline constexpr int TimeLeft = 0xb8;
        inline constexpr int TimeTop = 0xa0;
        inline constexpr int PlacesTop = 0xbe;
        inline constexpr int PlacesStep = 0xc;
        inline constexpr int PlacesRoom = 6;
        /// <summary>Port-only: with more commanders than fit, smaller letters closer together, and how many fit then.</summary>
        inline constexpr int PlacesSmallStep = 9;
        inline constexpr int PlacesSmallRoom = 8;
        /// <summary>Port-only: the art's stripes under the commanders, covered where the closer rows would run across them.</summary>
        inline constexpr int PlacesGroundLeft = 0x8;
        inline constexpr int PlacesGroundTop = 0xbc;
        inline constexpr int PlacesGroundWidth = 0xd4;
        inline constexpr int PlacesGroundHeight = 0x3c;
        inline constexpr int PlaceLeft = 0x1a;
        inline constexpr int PlaceNameLeft = 0x28;
        inline constexpr int PlaceKillsLeft = 0xcc;

        /// <summary>The switch over the pilots' boxes: a match's sides (1998's picture).</summary>
        inline constexpr int TabsLeft = 0xe4;
        inline constexpr int TabsTop = 0x1e;
        inline constexpr int TabsWidth = 0x148;
        inline constexpr int TabsHeight = 0xb;
        /// <summary>
        /// Port-only: any other pages' tabs (and a match's sides' in HD), 1998's drawn again, each as wide as its words
        /// between its insets. The lit one is steel of the panel's own colour (a bar's between the pilots' boxes, under
        /// its lit row) down over the panel's first plain row, which its HD art lights; the rest are plain dark. Each
        /// ends in 1998's corner, from this far before its black edge to past it, the next one showing past its tip.
        /// </summary>
        inline constexpr int TabInset = 7;
        inline constexpr int TabLeast = 60;
        inline constexpr int TabDarkHeight = TabsHeight - 2;
        inline constexpr int TabFoot = TabsHeight + 1;
        inline constexpr int TabEdge = 5;
        inline constexpr int TabTip = 2;
        inline constexpr int TabEndWidth = TabEdge + 2;
        inline constexpr int TabNotch = 3;
        inline constexpr int SteelLitRow = 0x6a;
        inline constexpr int SteelRow = SteelLitRow + 1;
        inline constexpr int SteelHeight = 2;
        inline constexpr int SteelLeft = TabsLeft + TabInset;
        inline constexpr int SteelWidth = 0x90;
        /// <summary>The steel picture's mean level, which its tint takes to the panel's; the dark's shares of the steel.</summary>
        inline constexpr int SteelLevel = 160;
        inline constexpr std::array<double, 3> TabDark = {0.46, 0.4, 0.4};
        /// <summary>
        /// Their words, 1998's height and strokes (its capitals 8 tall, their uprights 1.5 wide), smaller together where
        /// they don't fit; the line each is in the middle of (the lit one's a row lower), and 1998's teal for the ones
        /// behind.
        /// </summary>
        inline constexpr int TabWeight = 600;
        inline constexpr double TabLetters = 11.5;
        inline constexpr double TabLettersLeast = 8.5;
        inline constexpr int TabLine = TabsHeight - 1;
        inline constexpr int TabLitLine = TabsHeight + 1;
        inline constexpr uint8_t TabInk = 0xe8;

        /// <summary>Port-only: under the panel: the others' choices.</summary>
        inline constexpr int FootTop = PanelTop + PanelHeight + 3;
        inline constexpr int ChoicesWidth = PanelWidth;
        inline constexpr int ChoicesHeight = StyleSwitch::Height;
        inline constexpr int ChoicesInset = 6;
        inline constexpr int ChoicesTextTop = (ChoicesHeight - Letters::LettersHeight8) / 2;
        inline constexpr int ChoiceGap = 4;
        inline constexpr int ChoicesGap = 14;
        /// <summary>The least room a name is written in (three letters or so).</summary>
        inline constexpr int ChoiceNameLeast = 20;
        /// The line round the button the keys are on.
        inline constexpr int LitEdge = 1;
    }

    /// <summary>
    /// Release 12's LOAD MAP screen (its data/art/loadscreen.fit and MCFileScrollPane), which CLASSIC's CHOOSE MAP and
    /// CHOOSE CAMPAIGN wear (MCChooserClassic).
    /// </summary>
    namespace Chooser
    {
        inline constexpr int WindowLeft = 335;
        inline constexpr int WindowTop = 93;
        inline constexpr int WindowWidth = 290;
        inline constexpr int WindowHeight = 339;
        inline constexpr int ButtonWidth = 63;
        inline constexpr int ButtonHeight = 14;
        inline constexpr int LoadLeft = 538;
        inline constexpr int DeleteLeft = 467;
        inline constexpr int FootTop = 391;
        inline constexpr int CancelTop = 110;
        /// <summary>Port-only: where the window's title stands in it, a picture of its own.</summary>
        inline constexpr int TitleLeft = 12;
        inline constexpr int TitleTop = 12;
        inline constexpr int TitleWidth = 148;
        inline constexpr int TitleHeight = 20;
        /// <summary>The file list: its pane, its slider's column at its right.</summary>
        inline constexpr int PaneLeft = 359;
        inline constexpr int PaneTop = 172;
        inline constexpr int PaneWidth = 240;
        inline constexpr int PaneHeight = 144;
        /// <summary>A line: its words' left, a pixel more than its font's height, the picked one's bar.</summary>
        inline constexpr int NameLeft = 1;
        inline constexpr int LineGap = 1;
        inline constexpr int BarLeft = 1;
        inline constexpr int BarRight = PaneWidth - 0x12;
        inline constexpr uint8_t PickedBar = 0x14;
        /// <summary>The boxes under it: OPERATION#, MISSION#, RESOURCE POINTS, their words two pixels in.</summary>
        inline constexpr std::array<int, 3> BoxLeft = {PaneLeft, PaneLeft + 0x49, PaneLeft + 0x90};
        inline constexpr std::array<int, 3> BoxWidth = {0x37, 0x37, 0x60};
        inline constexpr int BoxTop = PaneTop + 0xa5;
        inline constexpr int BoxHeight = 0xe;
        inline constexpr int BoxInset = 2;
        /// <summary>
        /// Port-only: the box grown to the left (res/ui/art/load_window.png), with what 0.7.3's had no place for beside
        /// the list, in the same black well: the picked one's name on GAME LIST's line, its picture as tall as the list,
        /// its words, and two fields on OPERATION#'s line.
        /// </summary>
        inline constexpr int GrownLeft = Screen::ScreenWidth - WindowLeft - WindowWidth;
        inline constexpr int GrownWidth = WindowLeft + WindowWidth - GrownLeft;
        inline constexpr int PickLeft = GrownLeft + 24;
        inline constexpr int PickNameTop = 162;
        inline constexpr int PickNameWidth = 310;
        inline constexpr int PickPicture = 144;
        inline constexpr int PickWordsLeft = GrownLeft + 179;
        inline constexpr int PickWordsWidth = 153;
        inline constexpr int PickFieldLabelTop = 327;
        /// <summary>The two fields: whose it is (the longest credit fits), and its time limit or when it was saved.</summary>
        inline constexpr int AuthorWidth = 190;
        inline constexpr int WhenLeft = GrownLeft + 225;
        inline constexpr int WhenWidth = 107;
        inline constexpr int PickLine = 10;
        /// <summary>Port-only: a campaign's co-op campaigns' place in from its name.</summary>
        inline constexpr int RowInset = 10;
    }

    /// <summary>
    /// A value CLASSIC's sheets and documents (ui/classic/) name as var(--k-...): a number of 1998 pixels, written in bare
    /// (the document puts px after it, var(--k-x)px, so a data expression can count with it too), or a colour as
    /// "#rrggbb" (<see cref="Colour"/> set). The game writes each in as it reads a sheet or a document
    /// (MCRmlClassic::AddTokens), as it does tokens.rcss's.
    /// </summary>
    struct MCCssToken
    {
        std::string_view Name;
        int Number = 0;
        std::string_view Colour;
        /// <summary>A colour's logistics palette entry, which it is (a test reads the palette to check).</summary>
        uint8_t Entry = 0;
    };

    inline constexpr std::array CssTokens = {
        // The stage and the letters (classic.rcss).
        MCCssToken{"--k-black", 0, "#000000", Colour::Black},
        MCCssToken{"--k-switch-ink", 0, StyleSwitch::RetailInk, Colour::LabelCyan},
        MCCssToken{"--k-switch-held", 0, "#fcfcfc", Campaign::CaretColour},
        MCCssToken{"--k-screen-width", Screen::ScreenWidth},
        MCCssToken{"--k-screen-height", Screen::ScreenHeight},
        MCCssToken{"--k-letters-8", Letters::LettersHeight8},
        MCCssToken{"--k-letters-10", Letters::LettersHeight10},
        MCCssToken{"--k-letters-12", Letters::LettersHeight12},
        // The campaign pages (campaign.rcss): the unit box's darkening, the operation's video, the right part.
        MCCssToken{"--k-campaign-box-left", Campaign::BoxLeft},
        MCCssToken{"--k-campaign-box-top", Campaign::BoxTop},
        MCCssToken{"--k-campaign-box-width", Campaign::BoxWidth},
        MCCssToken{"--k-campaign-box-height", Campaign::BoxHeight},
        MCCssToken{"--k-campaign-operation-left", Campaign::OperationLeft},
        MCCssToken{"--k-campaign-operation-top", Campaign::OperationTop},
        MCCssToken{"--k-campaign-operation-width", Campaign::OperationWidth},
        MCCssToken{"--k-pane-left", Screen::PaneLeft},
        MCCssToken{"--k-pane-top", Screen::PaneTop},
        MCCssToken{"--k-pane-width", Screen::PaneWidth},
        // A match's chat box: the box that takes the keys (its words drawn apart).
        MCCssToken{"--k-campaign-keys-left", Campaign::ChatBoxLeft + ChatBox::KeysLeft},
        MCCssToken{"--k-campaign-keys-top", Campaign::ChatBoxTop + ChatBox::KeysTop},
        MCCssToken{"--k-chat-keys-height", ChatBox::KeysHeight},
        // The room (room.rml, room.rcss).
        // The bar's row: SESSION CONTROL's place (the bar's first button's) and EXIT MULTIPLAYER's (its second's).
        MCCssToken{"--k-room-bar-left", Campaign::ButtonLeft},
        MCCssToken{"--k-room-bar-top", Campaign::ButtonTop},
        MCCssToken{"--k-room-bar-width", Campaign::ButtonWidth},
        MCCssToken{"--k-room-bar-height", Campaign::ButtonHeight},
        MCCssToken{"--k-room-exit-top", Campaign::ButtonTop + Campaign::ButtonStep},
        // LOAD MAP, BEGIN PLANNING.
        MCCssToken{"--k-room-load-map-left", Room::LoadMapLeft},
        MCCssToken{"--k-room-load-map-top", Room::LoadMapTop},
        MCCssToken{"--k-room-load-map-width", Room::LoadMapWidth},
        MCCssToken{"--k-room-load-map-height", Room::LoadMapHeight},
        MCCssToken{"--k-room-begin-left", Room::BeginLeft},
        MCCssToken{"--k-room-begin-top", Room::BeginTop},
        MCCssToken{"--k-room-begin-width", Room::BeginWidth},
        MCCssToken{"--k-room-begin-height", Room::BeginHeight},
        // The RP spinners.
        MCCssToken{"--k-room-spin-width", Room::SpinWidth},
        MCCssToken{"--k-room-spin-height", Room::SpinHeight},
        MCCssToken{"--k-room-spin1-left", Room::SpinLeft[0]},
        MCCssToken{"--k-room-spin2-left", Room::SpinLeft[1]},
        MCCssToken{"--k-room-spin-up-top", Room::SpinUpTop},
        MCCssToken{"--k-room-spin-down-top", Room::SpinDownTop},
        // The tech bases.
        MCCssToken{"--k-room-tech-top", Room::TechTop},
        MCCssToken{"--k-room-tech-width", Room::TechWidth},
        MCCssToken{"--k-room-tech-height", Room::TechHeight},
        MCCssToken{"--k-room-tech1-all-left", Room::TechAllLeft[0]},
        MCCssToken{"--k-room-tech2-all-left", Room::TechAllLeft[1]},
        MCCssToken{"--k-room-tech1-is-left", Room::TechIsLeft[0]},
        MCCssToken{"--k-room-tech1-clan-left", Room::TechClanLeft[0]},
        MCCssToken{"--k-room-tech2-is-left", Room::TechIsLeft[1]},
        MCCssToken{"--k-room-tech2-clan-left", Room::TechClanLeft[1]},
        // A player's name and the teams' places.
        MCCssToken{"--k-room-name-width", Room::PlayerNameWidth},
        MCCssToken{"--k-room-name-height", Room::PlayerNameHeight},
        MCCssToken{"--k-room-name-number-left", Room::PlayerNumberLeft},
        MCCssToken{"--k-room-name-number-top", Room::PlayerNumberTop},
        MCCssToken{"--k-room-name-number-width", Room::PlayerNumberWidth},
        MCCssToken{"--k-room-name-number-height", Room::PlayerNumberHeight},
        MCCssToken{"--k-room-name-text-left", Room::PlayerTextLeft},
        MCCssToken{"--k-room-name-text-top", Room::PlayerTextTop},
        MCCssToken{"--k-room-place-width", Room::TeamPlaceWidth},
        MCCssToken{"--k-room-place-last-width", Room::TeamPlaceWidth - Room::TeamLastLess},
        MCCssToken{"--k-room-place-height", Room::TeamPlaceHeight},
        MCCssToken{"--k-room-place-top", Room::TeamPlaceTop},
        MCCssToken{"--k-room-place-step", Room::TeamPlaceStep},
        MCCssToken{"--k-room-place-last-less", Room::TeamLastLess},
        MCCssToken{"--k-room-place1-left", Room::TeamPlaceLeft[0]},
        MCCssToken{"--k-room-place2-left", Room::TeamPlaceLeft[1]},
        MCCssToken{"--k-room-place1-name-left", Room::TeamPlaceLeft[0] + Room::TeamNameInset},
        MCCssToken{"--k-room-place2-name-left", Room::TeamPlaceLeft[1] + Room::TeamNameInset},
        MCCssToken{"--k-room-place-name-top", Room::TeamPlaceTop + Room::TeamNameInset},
        // The update's line and the start's waits: the grey-edged well, the amber text.
        MCCssToken{"--k-room-foot-left", Room::FootLineLeft},
        MCCssToken{"--k-room-foot-top", Room::FootLineTop},
        MCCssToken{"--k-room-foot-width", Room::FootLineInside},
        MCCssToken{"--k-room-foot-height", Room::FootLineHeight},
        MCCssToken{"--k-room-foot-border", Room::FootLineBorder},
        MCCssToken{"--k-room-foot-inset", Room::FootLineLeft + Room::FootLineBorder},
        MCCssToken{"--k-room-foot-edge", 0, "#848484", Room::FootLineEdge},
        MCCssToken{"--k-room-update-text-top", Room::UpdateTextTop},
        MCCssToken{"--k-room-update-text", 0, "#fca03c", Room::UpdateTextColour},
        MCCssToken{"--k-room-waits-text-top", Room::WaitsTextTop},
        // The chat's TEAM button, the box that takes the keys and the black ground under both, in the chat window.
        MCCssToken{"--k-room-team-left", Room::BoxLeft + ChatBox::TeamLeft - Room::OptionList::Left},
        MCCssToken{"--k-room-team-top", Room::BoxTop + ChatBox::TeamTop - Room::OptionList::Top},
        MCCssToken{"--k-room-team-width", ChatBox::TeamWidth},
        MCCssToken{"--k-room-team-height", ChatBox::TeamHeight},
        MCCssToken{"--k-room-keys-left", Room::BoxLeft + ChatBox::KeysLeft - Room::OptionList::Left},
        MCCssToken{"--k-room-keys-top", Room::BoxTop + ChatBox::KeysTop - Room::OptionList::Top},
        MCCssToken{"--k-room-keys-width", ChatBox::KeysWidth},
        // The chat window (which MATCH OPTIONS takes the place of): its place, frame, history, scroll bar.
        MCCssToken{"--k-room-window-left", Room::OptionList::Left},
        MCCssToken{"--k-room-window-top", Room::OptionList::Top},
        MCCssToken{"--k-room-window-width", Room::OptionList::Width},
        MCCssToken{"--k-room-window-height", Room::OptionList::Height},
        MCCssToken{"--k-room-history-top", Room::HistoryTop},
        MCCssToken{"--k-room-history-height", Room::HistoryShown},
        MCCssToken{"--k-room-scroll-left", Room::ScrollLeft},
        MCCssToken{"--k-room-scroll-width", Scroll::SliderWidth},
        // MATCH OPTIONS' list: its titles, rows, setting boxes and scroll bar.
        MCCssToken{"--k-opt-title-top", Room::OptionList::TitleTop},
        MCCssToken{"--k-opt-title-line", Room::OptionList::TitleLineY},
        MCCssToken{"--k-opt-rows-top", Room::OptionList::RowsTop},
        MCCssToken{"--k-opt-rows-height", Room::OptionList::TrackHeight},
        MCCssToken{"--k-opt-row", Room::OptionList::RowHeight},
        MCCssToken{"--k-opt-line", Room::OptionList::LineHeight},
        MCCssToken{"--k-opt-first-line", Room::OptionList::TextOffset},
        MCCssToken{"--k-opt-second-line", Room::OptionList::LineHeight + Room::OptionList::TextOffset},
        MCCssToken{"--k-opt-heading-left", Room::OptionList::HeadingLeft},
        MCCssToken{"--k-opt-name-left", Room::OptionList::NameLeft},
        MCCssToken{"--k-opt-box-text-left", Room::OptionList::BoxTextLeft},
        MCCssToken{"--k-opt-box-height", Room::OptionList::LineHeight - 1},
        MCCssToken{"--k-opt-scroll-left", Room::OptionList::ScrollBarLeft},
        MCCssToken{"--k-opt-scroll-width", Room::OptionList::ScrollBarWidth - 1},
        MCCssToken{"--k-opt-status-top", Room::OptionList::Height - Room::OptionList::StatusHeight},
        MCCssToken{"--k-opt-status-text",
                   Room::OptionList::Height - Room::OptionList::StatusHeight + Room::OptionList::StatusTextOffset},
        MCCssToken{"--k-opt-outline", 0, "#303030", 0x13},
        MCCssToken{"--k-opt-track", 0, "#202020", 0x12},
        MCCssToken{"--k-opt-thumb", 0, "#747474", 0x17},
        MCCssToken{"--k-opt-rule", 0, "#404040", 0x14},
        MCCssToken{"--k-opt-title", 0, "#949494", 0x19},
        MCCssToken{"--k-opt-name", 0, "#7cd4ec", 0xe3},
        MCCssToken{"--k-opt-dim", 0, "#646464", 0x16},
        MCCssToken{"--k-opt-box-text", 0, "#dcdcdc", 0x1d},
        MCCssToken{"--k-opt-heading", 0, "#fca03c", 0xac},
        // Port-only: a co-op campaign's SEATS over the teams' place: TEAM 1's blue and the panels' stone.
        MCCssToken{"--k-seats-left", Room::SeatsLeft},
        MCCssToken{"--k-seats-top", Room::SeatsTop},
        MCCssToken{"--k-seats-width", Room::SeatsWidth},
        MCCssToken{"--k-seats-height", Room::SeatsHeight},
        MCCssToken{"--k-seats-head", Room::SeatsHead},
        MCCssToken{"--k-seats-row", Room::SeatsRow},
        MCCssToken{"--k-seats-blue", 0, "#0c346c", 0x80},
        MCCssToken{"--k-seats-stone", 0, "#3c3838", 0x35},
        // Port-only: what 0.7.3's room never had; a button's light from its top, and held.
        MCCssToken{"--k-add-line", Room::Added::Line},
        MCCssToken{"--k-add-gap", Room::Added::Gap},
        MCCssToken{"--k-add-gap-wide", Room::Added::GapWide},
        MCCssToken{"--k-add-pad", Room::Added::Pad},
        MCCssToken{"--k-add-pad-wide", Room::Added::PadWide},
        MCCssToken{"--k-add-load-map-raised", Room::Added::LoadMapRaisedTop},
        MCCssToken{"--k-add-campaign-top", Room::Added::ChooseCampaignTop},
        MCCssToken{"--k-add-let-in-width", Room::Added::LetInWidth},
        MCCssToken{"--k-add-plate-height", Room::Added::PlateHeight},
        MCCssToken{"--k-add-plate-size", Room::Added::PlateSize},
        MCCssToken{"--k-add-small-height", Room::Added::SmallPlateHeight},
        MCCssToken{"--k-add-small-size", Room::Added::SmallPlateSize},
        MCCssToken{"--k-add-wait-bar-left", Room::Added::WaitBarLeft},
        MCCssToken{"--k-add-wait-gap", Room::Added::WaitGap},
        MCCssToken{"--k-add-side-height", Room::Added::NoteHeight},
        MCCssToken{"--k-add-orders-line", Room::Added::OrdersLine},
        MCCssToken{"--k-add-orders-bar", Room::Added::OrdersBarWidth},
        MCCssToken{"--k-add-orders-thumb", Room::Added::OrdersThumbHeight},
        MCCssToken{"--k-add-title-height", Room::Added::SeatsTitleHeight},
        MCCssToken{"--k-add-title-size", Room::Added::SeatsTitleSize},
        MCCssToken{"--k-add-seat-height", Room::Added::SeatHeight},
        MCCssToken{"--k-add-seat-inside", Room::Added::SeatInside},
        MCCssToken{"--k-add-number-width", Room::Added::SeatNumberWidth},
        MCCssToken{"--k-add-number-size", Room::Added::SeatNumberSize},
        MCCssToken{"--k-add-card-left", Room::Added::SeatCardLeft},
        MCCssToken{"--k-add-facts-top", Room::Added::SeatFactsTop},
        MCCssToken{"--k-add-seat-side-top", Room::Added::SeatSideTop},
        MCCssToken{"--k-add-seat-side-height", Room::Added::SeatSideHeight},
        MCCssToken{"--k-add-seat-button-width", Room::Added::SeatButtonWidth},
        MCCssToken{"--k-add-seat-button-height", Room::Added::SeatButtonHeight},
        MCCssToken{"--k-add-seat-button-size", Room::Added::SeatButtonSize},
        MCCssToken{"--k-add-mission-width", Room::Added::MissionNameWidth},
        // LOAD MAP's screen (chooser.rcss).
        MCCssToken{"--k-load-button-width", Chooser::ButtonWidth},
        MCCssToken{"--k-load-button-height", Chooser::ButtonHeight},
        MCCssToken{"--k-load-left", Chooser::LoadLeft},
        MCCssToken{"--k-load-delete-left", Chooser::DeleteLeft},
        MCCssToken{"--k-load-foot-top", Chooser::FootTop},
        MCCssToken{"--k-load-cancel-top", Chooser::CancelTop},
        MCCssToken{"--k-load-pane-left", Chooser::PaneLeft},
        MCCssToken{"--k-load-pane-top", Chooser::PaneTop},
        MCCssToken{"--k-load-pane-width", Chooser::PaneWidth},
        MCCssToken{"--k-load-pane-height", Chooser::PaneHeight},
        MCCssToken{"--k-load-grown-left", Chooser::PickLeft},
        MCCssToken{"--k-load-name-top", Chooser::PickNameTop},
        MCCssToken{"--k-load-name-width", Chooser::PickNameWidth},
        MCCssToken{"--k-load-picture", Chooser::PickPicture},
        MCCssToken{"--k-load-words-left", Chooser::PickWordsLeft},
        MCCssToken{"--k-load-words-width", Chooser::PickWordsWidth},
        MCCssToken{"--k-load-author-width", Chooser::AuthorWidth},
        MCCssToken{"--k-load-when-left", Chooser::WhenLeft},
        MCCssToken{"--k-load-when-width", Chooser::WhenWidth},
        MCCssToken{"--k-load-label-top", Chooser::PickFieldLabelTop},
        MCCssToken{"--k-load-field-top", Chooser::BoxTop},
        MCCssToken{"--k-load-field-height", Chooser::BoxHeight},
        MCCssToken{"--k-load-field-inset", Chooser::BoxInset},
        MCCssToken{"--k-load-line", Chooser::PickLine},
        MCCssToken{"--k-switch-room-right", StyleSwitch::RoomRight},
        MCCssToken{"--k-switch-campaign-right", StyleSwitch::CampaignRight},
        MCCssToken{"--k-switch-top", StyleSwitch::Top},
        MCCssToken{"--k-switch-width", StyleSwitch::Width},
        MCCssToken{"--k-switch-height", StyleSwitch::Height},
        // The mission's results (results.rcss): the ways on, the tabs, the salvage's list and column, the foot.
        MCCssToken{"--k-results-button-top", Results::PanelTop + Results::ButtonTop},
        MCCssToken{"--k-results-button-width", Results::ButtonWidth},
        MCCssToken{"--k-results-button-height", Results::ButtonHeight},
        MCCssToken{"--k-results-lit-edge", Results::LitEdge},
        MCCssToken{"--k-results-move-on-left", Results::PanelLeft + Results::MoveOnLeft},
        MCCssToken{"--k-results-rematch-left", Results::PanelLeft + Results::RematchLeft},
        MCCssToken{"--k-results-retry-left", Results::PanelLeft + Results::RetryLeft},
        MCCssToken{"--k-results-retry-width", Results::RetryWidth},
        MCCssToken{"--k-results-tabs-left", Results::PanelLeft + Results::TabsLeft},
        MCCssToken{"--k-results-tabs-top", Results::PanelTop + Results::TabsTop},
        MCCssToken{"--k-results-tabs-width", Results::TabsWidth},
        MCCssToken{"--k-results-tabs-height", Results::TabsHeight},
        MCCssToken{"--k-results-tab-inset", Results::TabInset},
        MCCssToken{"--k-results-tab-weight", Results::TabWeight},
        MCCssToken{"--k-results-tab-ink", 0, "#007c6c", Results::TabInk},
        MCCssToken{"--k-results-salvage-left", Results::PanelLeft + Results::SalvageLeft},
        MCCssToken{"--k-results-salvage-top", Results::PanelTop + Results::SalvageTop},
        MCCssToken{"--k-results-salvage-width", Results::SalvageWidth},
        MCCssToken{"--k-results-salvage-height", Results::SalvageHeight},
        MCCssToken{"--k-results-column-left", Results::PanelLeft + Results::ColumnLeft},
        MCCssToken{"--k-results-column-width", Results::ColumnWidth},
        MCCssToken{"--k-add-plate-light", 0, "#c8c8c8", 0x1c},
        MCCssToken{"--k-add-plate-held", 0, "#303030", 0x13},
        // The carets: the chat's height, the width both share and their colour.
        MCCssToken{"--k-room-caret-width", Campaign::CaretWidth},
        MCCssToken{"--k-room-caret", 0, "#fcfcfc", Campaign::CaretColour},
        // The player list, the map's box and the chat's tabs.
        MCCssToken{"--k-room-pool-left", Room::PoolWellLeft},
        MCCssToken{"--k-room-pool-well-top", Room::PoolWellTop},
        MCCssToken{"--k-room-pool-width", Room::PoolWellWidth},
        MCCssToken{"--k-room-pool-well-height", Room::PoolWellHeight},
        MCCssToken{"--k-room-pool-top", Room::PoolBarTop},
        MCCssToken{"--k-room-pool-height", Room::PoolBarHeight},
        MCCssToken{"--k-room-pool-step", Room::PoolStep},
        MCCssToken{"--k-room-pool-bar", 0, "#202020", Room::PoolBarColour},
        MCCssToken{"--k-room-pool-name-left", Room::PoolNameLeft},
        MCCssToken{"--k-room-pool-name-top", Room::PoolNameTop},
        MCCssToken{"--k-room-map-left", Room::MapLeft},
        MCCssToken{"--k-room-map-top", Room::MapTop},
        MCCssToken{"--k-room-map-width", Room::MapWidth},
        MCCssToken{"--k-room-map-height", Room::MapHeight},
        MCCssToken{"--k-room-tab-left", Campaign::TabLeft},
        MCCssToken{"--k-room-tab-top", Room::TabsTop},
        MCCssToken{"--k-room-tab-width", Campaign::TabWidth},
        MCCssToken{"--k-room-tab-height", Campaign::TabHeight},
        MCCssToken{"--k-room-tab-behind-top", Room::TabBehindTop},
        MCCssToken{"--k-room-tab-behind-height", Room::TabBehindHeight},
        MCCssToken{"--k-room-tab-blink-left", Campaign::ChatBlinkLeft},
        MCCssToken{"--k-room-tab-blink-width", Campaign::ChatBlinkWidth},
        MCCssToken{"--k-room-tab-blink-height", Campaign::ChatBlinkHeight},
        MCCssToken{"--k-room-tab-zone-left", Room::TabZoneLeft},
        MCCssToken{"--k-room-tab-zone-width", Room::TabZoneWidth},
        MCCssToken{"--k-room-tab-zone-top", Room::TabZoneTop},
        MCCssToken{"--k-room-tab-zone-height", Room::TabZoneHeight},
        // The mission's, map's and time's texts, and each team's points per player.
        MCCssToken{"--k-room-info-left", Room::InfoLeft},
        MCCssToken{"--k-room-info-top", Room::InfoTop},
        MCCssToken{"--k-room-info-map-top", Room::InfoMapTop},
        MCCssToken{"--k-room-info-time-left", Room::InfoTimeLeft},
        MCCssToken{"--k-room-each1-left", Room::EachLeft[0]},
        MCCssToken{"--k-room-each2-left", Room::EachLeft[1]},
        MCCssToken{"--k-room-each-top", Room::EachTop},
        // The bar's row: the lights (their backing, each light and its status), the ticker, the clock.
        MCCssToken{"--k-room-lights-back-left", Lights::BackLeft},
        MCCssToken{"--k-room-lights-back-width", Lights::BackWidth},
        MCCssToken{"--k-room-lights-back-height", Lights::LightHeight},
        MCCssToken{"--k-room-lights-left", Lights::LightsLeft},
        MCCssToken{"--k-room-light-width", Lights::LightWidth},
        MCCssToken{"--k-room-light-height", Lights::LightHeight},
        MCCssToken{"--k-room-light-status-top", Lights::StatusTop},
        MCCssToken{"--k-room-light-status-size", Lights::StatusSize},
        MCCssToken{"--k-room-ticker-left", Campaign::TickerLeft},
        MCCssToken{"--k-room-ticker-top", Campaign::TickerTop},
        MCCssToken{"--k-room-ticker-width", Campaign::TickerWidth},
        MCCssToken{"--k-room-ticker-height", Campaign::TickerHeight},
        MCCssToken{"--k-room-ticker-back", 0, "#680000", Campaign::TickerBack},
        MCCssToken{"--k-room-clock-left", Campaign::ClockLeft},
        MCCssToken{"--k-room-clock-top", Campaign::PointsTop},
        MCCssToken{"--k-room-clock-width", Campaign::ClockWidth},
        MCCssToken{"--k-room-clock-height", Campaign::BackHeight},
        MCCssToken{"--k-room-clock-text-left", Campaign::ClockTextLeft},
        MCCssToken{"--k-room-clock-text-top", Campaign::FiguresTop},
        // The map's description.
        MCCssToken{"--k-room-description-left", Room::DescriptionLeft},
        MCCssToken{"--k-room-description-top", Room::DescriptionTop},
        MCCssToken{"--k-room-description-width", Room::DescriptionWidth},
        MCCssToken{"--k-room-description-height", Room::DescriptionHeight},
        MCCssToken{"--k-room-description-inset", Room::DescriptionInset},
        MCCssToken{"--k-room-description-pitch", Room::DescriptionPitch},
        // The RP boxes: the black ground, the figure, the box that takes the keys.
        MCCssToken{"--k-room-points-top", Room::PointsFillTop},
        MCCssToken{"--k-room-points-width", Room::PointsFillWidth},
        MCCssToken{"--k-room-points-height", Room::PointsFillHeight},
        MCCssToken{"--k-room-points-text-top", Room::PointsTextTop},
        MCCssToken{"--k-room-points-keys-width", Room::PointsKeysWidth},
        MCCssToken{"--k-room-points-keys-height", Room::PointsKeysHeight},
        MCCssToken{"--k-room-points1-left", Room::PointsLeft[0]},
        MCCssToken{"--k-room-points2-left", Room::PointsLeft[1]},
        MCCssToken{"--k-room-points1-text-left", Room::PointsLeft[0] + Room::PointsInset},
        MCCssToken{"--k-room-points2-text-left", Room::PointsLeft[1] + Room::PointsInset},
    };
}
