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
            {{14, 88, 150, 40}, {88, 102, 150, 40}, {102, 381, 100, 60}, {381, 394, 150, 40}, {394, 480, 182, 20}}};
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
    }

    /// <summary>PURCHASING (MCPurchaseClassic).</summary>
    namespace Purchase
    {
    }

    /// <summary>The 'MECH BAY (MCMechBayClassic).</summary>
    namespace MechBay
    {
    }

    /// <summary>The parts the pages share: a unit's tile, a 'MECH BAY row, the weapon list, the sliders (MCClassicParts).</summary>
    namespace Parts
    {
    }

    /// <summary>The inventory's rows and INVENTORY INFORMATION (MCClassicInventory).</summary>
    namespace Inventory
    {
    }

    /// <summary>The room (MCRoomClassic).</summary>
    namespace Room
    {
    }

    /// <summary>A match's chat box and lights (MCClassicMatch).</summary>
    namespace Match
    {
    }
}
