#include "stdafx.h"
#include "logistics/MCClassicInventory.h"
#include "MCPort.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "logistics/MCClassicTokens.h"
#include "logistics/MCStore.h"
#include "main/MCGameStrings.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogMechList.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogVehicleList.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "object/MCMasterComponent.h"
#include "ui/MCRmlArt.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace
{
    using namespace MCClassicTokens::Colour;
    using namespace MCClassicTokens::Screen;
    using namespace MCClassicTokens::Scroll;
    using namespace MCClassicTokens::Tile;
    using namespace MCClassicTokens::Rating;
    using namespace MCClassicTokens::Blink;

    using MCTab = MCClassicInventory::MCTab;

    /// <summary>The tabs' header (lscdw*) and INVENTORY INFORMATION's blank box (lscii*), by tab.</summary>
    constexpr std::array<std::string_view, MCClassicInventory::Tabs> HeaderArt = {
        "art:logart/lscdwm", "art:logart/lscdwp", "art:logart/lscdwc", "art:logart/lscdwv"};
    constexpr int HeaderLeft = 0xc4;
    constexpr int HeaderTop = 0x65;
    constexpr int HeaderWidth = 13;
    constexpr int HeaderHeight = 281;
    constexpr std::array<std::string_view, MCClassicInventory::Tabs> InfoArt = {
        "art:logart/lsciim", "art:logart/lsciip", "art:logart/lsciic", "art:logart/lsciiv"};
    constexpr int InfoLeft = 2;
    constexpr int InfoTop = 0x18a;
    constexpr int InfoWidth = 207;
    constexpr int InfoHeight = 84;
    /// <summary>
    /// Port-only: the pages' pictures' size, and their bar's row on a wide stage: its slice under the ticker (the left
    /// column's), and its metal's between the right part's label and RP (repeated across what the right part's larger
    /// drawing past 16:9 takes).
    /// </summary>
    constexpr int PictureWidth = 640;
    constexpr int PictureHeight = 480;
    constexpr MCPainter::MCStretch TickerSlice{.SliceLeft = 100, .SliceWidth = 40};
    constexpr MCPainter::MCStretch LabelSlice{.SliceLeft = 400, .SliceWidth = 40};
    /// <summary>
    /// Port-only: INVENTORY INFORMATION's box's slice right of its words (the page's well's), repeated across a wide
    /// stage's extra width.
    /// </summary>
    constexpr MCPainter::MCBand InfoBand{.Bottom = InfoHeight,
                                         .SliceLeft =
                                             MCClassicTokens::InventoryList::PageBands.back().SliceLeft - InfoLeft,
                                         .SliceWidth = MCClassicTokens::InventoryList::PageBands.back().SliceWidth};

    /// <summary>A row's art (invblock, the components' by range) and its square well's picture.</summary>
    constexpr std::string_view RowArt = "art:logart/invblock";
    constexpr int RowArtWidth = 171;
    constexpr int RowArtHeight = 43;
    constexpr std::string_view ShortRowArt = "art:logart/greeninv";
    constexpr std::string_view MediumRowArt = "art:logart/blueinv";
    constexpr std::string_view LongRowArt = "art:logart/redinv";
    constexpr std::string_view ComponentPicture = "art:logart/lscicc{:02}";
    /// <summary>
    /// Port-only: a row's art's slice right of its words, alike all the way across (each kind's, green, red and greyed
    /// too), repeated across a wide stage's extra width.
    /// </summary>
    constexpr int RowSliceLeft = 150;
    constexpr int RowSliceWidth = 10;
    constexpr int SquareLeft = 3;
    constexpr int SquareTop = 2;
    constexpr int SquareSize = 30;
    constexpr int NameLeft = 0x26;
    constexpr int NameTop = 7;
    constexpr int LineTop = 0x15;
    constexpr int CountLeft = 0x67;
    constexpr uint32_t MechLineString = 0x4e;
    constexpr uint32_t VehicleLineString = 0x53;
    constexpr uint32_t MechWarriorString = 0x287;
    constexpr uint32_t InventoryString = 0x37d;
    constexpr uint32_t FirstRank = 0x70;
    constexpr int32_t Ranks = 4;
    constexpr uint32_t TonsString = 0x6e;
    constexpr int StringBuffer = 0xfe;
    constexpr int TonsBuffer = 0x1e;

    /// <summary>A row's diagram: its keyed view (0x1c x 0x1e at (5, 2)), the outline's place in it, the rating bar.</summary>
    constexpr int DiagramLeft = 5;
    constexpr int DiagramTop = 2;
    constexpr int DiagramWidth = 0x1c;
    constexpr int DiagramHeight = 0x1e;
    constexpr int MechOutlineLeft = 2;
    constexpr int BarBottom = 0x1b;
    constexpr double BarPixels = 26.0;
    constexpr int MechLocations = 8;
    constexpr int VehicleLocations = 5;

    /// <summary>A clan component's mark in its range's colour: each column's top row (to row 8).</summary>
    constexpr std::array<std::pair<int, int>, 5> ClanMark = {{{5, 7}, {6, 5}, {7, 4}, {8, 5}, {9, 7}}};
    constexpr int ClanMarkBottom = 8;
    constexpr int ClanTech = 1;

    /// <summary>INVENTORY INFORMATION's details (release 12's DrawMechInfo and its kin), on the screen.</summary>
    constexpr int DetailsSquareLeft = 9;
    constexpr int DetailsSquareTop = 0x191;
    constexpr int DetailsLeft = 0x53;
    constexpr int DetailsRight = 0xa8;
    constexpr int VehicleArmorLeft = 0xa9;
    constexpr std::array<int, 3> DetailsRows = {0x193, 0x19c, 0x1a5};
    constexpr int DescriptionLeft = 8;
    constexpr int DescriptionTop = 0x1b3;
    constexpr int DescriptionWidth = 0xc3;
    constexpr int ComponentDescriptionWidth = 0xc5;
    constexpr int DescriptionHeight = 0x26;
    constexpr int PilotSkillLeft = 0x56;
    constexpr std::array<std::pair<size_t, int>, 4> PilotSkills = {{{3, 0x192}, {0, 0x19b}, {1, 0x1a4}, {2, 0x1ad}}};
    constexpr int PortraitLeft = 9;
    constexpr int PortraitTop = 0x196;
    constexpr int RankLeft = 0x9c;
    constexpr int RankTop = 0x19a;
    constexpr int PipLeft = 0xf;
    constexpr int PipTop = 0x192;
    constexpr int PilotDescriptionLeft = 7;
    constexpr int PilotDescriptionTop = 0x1b8;
    constexpr int PilotDescriptionHeight = 0x22;

    /// <summary>The icon carried (release 12's MCDragIcon from an inventory row): the row's (2, 1) at its corner.</summary>
    constexpr int IconFromRowX = 2;
    constexpr int IconFromRowY = 1;

    std::string GameString(uint32_t id, int buffer = StringBuffer)
    {
        return LoadGameString(id, buffer);
    }

    std::string RankName(int32_t rank)
    {
        return rank >= 0 && rank < Ranks ? GameString(FirstRank + static_cast<uint32_t>(rank)) : std::string();
    }

    std::string_view RowArtOf(const MCLogInventoryItem& part)
    {
        const MCMasterComponent& component = MasterComponentList[part.MasterID];
        const float range = IsWeapon(component.Form) ? component.WeaponRange[3] : 0.0f;
        return range < ShortRange ? ShortRowArt : range < MediumRange ? MediumRowArt : LongRowArt;
    }

    /// <summary>
    /// A unit's <c>unit:</c> outline where release 12 drew it (its states as its row worked them out), ended by
    /// <paramref name="ending"/>: MCRmlArt::AsReleased where release 12 drew it on the screen (a row, an inventory row's
    /// INVENTORY INFORMATION), AsReleasedPixels where it drew it in a picture of its own first (the 'MECH BAY's force
    /// 'Mech's, its repair block's DragPort).
    /// </summary>
    template <size_t Locations>
    std::string OutlineOf(bool mech, int32_t nameIndex, const std::array<std::optional<int32_t>, Locations>& states,
                          std::string_view ending)
    {
        return MCRmlArt::UnitSource(mech, nameIndex, states) + std::string(ending);
    }
}

const void* MCClassicInventory::MCRow::Key() const
{
    return Mech != nullptr      ? static_cast<const void*>(Mech.get())
           : Warrior != nullptr ? static_cast<const void*>(Warrior.get())
           : Part != nullptr    ? static_cast<const void*>(Part.get())
                                : static_cast<const void*>(Vehicle.get());
}

MCClassicInventory::MCClassicInventory(const MCClassicHost& host)
    : _Host(host), _Scroll(MCClassicTokens::InventoryList::Height)
{
}

int MCClassicInventory::ContentHeightOf(size_t rows)
{
    return std::max(static_cast<int>(rows) * MCClassicTokens::InventoryList::RowHeight,
                    MCClassicTokens::InventoryList::Height);
}

void MCClassicInventory::SetUp(MCTab tab, bool resetScroll, bool blank)
{
    if (GlobalLog() != nullptr)
    {
        GlobalLog()->CurrentInvTab = static_cast<int32_t>(tab);
    }

    ShowTab(tab, resetScroll, blank);
}

void MCClassicInventory::ShowTab(MCTab tab, bool resetScroll, bool blank)
{
    _Tab = tab;

    if (blank)
    {
        Blank();
    }

    Refresh(resetScroll);
}

void MCClassicInventory::Blank()
{
    Blank(_Tab);
}

void MCClassicInventory::Blank(MCTab art)
{
    _InfoArt = art;
    _Details.reset();
}

void MCClassicInventory::Lift(const MCRow& row)
{
    _Lifted = row;
    Refresh(false);
}

void MCClassicInventory::Unlift()
{
    _Lifted.reset();
}

std::vector<MCClassicInventory::MCRow> MCClassicInventory::Rows() const
{
    std::vector<MCRow> rows;
    const std::shared_ptr<MCLogistics> log = GlobalLog();

    if (log == nullptr)
    {
        return rows;
    }

    const auto lifted = [this](const void* key) { return _Lifted.has_value() && _Lifted->Key() == key; };

    switch (_Tab)
    {
        case MCTab::Mechs:
        {
            for (const std::shared_ptr<MCLogMech>& mech : log->MechList->Mechs)
            {
                if (!lifted(mech.get()))
                {
                    rows.push_back(MCRow{.Mech = mech});
                }
            }

            break;
        }
        case MCTab::Pilots:
        {
            for (const std::shared_ptr<MCLogWarrior>& warrior : log->WarriorList->Warriors)
            {
                if (!lifted(warrior.get()))
                {
                    rows.push_back(MCRow{.Warrior = warrior});
                }
            }

            break;
        }
        case MCTab::Components:
        {
            std::vector<std::shared_ptr<MCLogInventoryItem>> parts;

            for (const std::shared_ptr<MCLogInventoryItem>& part : log->ComponentInventory->Items)
            {
                if (part->ListIndex >= 0 && !lifted(part.get()))
                {
                    parts.push_back(part);
                }
            }

            std::ranges::stable_sort(parts, {}, &MCLogInventoryItem::ListIndex);

            for (std::shared_ptr<MCLogInventoryItem>& part : parts)
            {
                rows.push_back(MCRow{.Part = std::move(part)});
            }

            break;
        }
        case MCTab::Vehicles:
        {
            for (const std::shared_ptr<MCLogVehicle>& vehicle : log->VehicleList->Vehicles)
            {
                if (!lifted(vehicle.get()))
                {
                    rows.push_back(MCRow{.Vehicle = vehicle});
                }
            }

            break;
        }
    }

    return rows;
}

void MCClassicInventory::Refresh(bool resetScroll)
{
    const std::vector<MCRow> rows = Rows();
    _Scroll.Show(ContentHeightOf(rows.size()), !resetScroll);
    _Scroll.SetRowHeight(rows.empty() ? 0 : MCClassicTokens::InventoryList::RowHeight);

    // A row's diagram is worked out at its first showing and kept while the row lives (release 12's rows).
    const auto listed = [&rows, this](const void* key)
    {
        return (_Lifted.has_value() && _Lifted->Key() == key) ||
               std::ranges::any_of(rows, [key](const MCRow& row) { return row.Key() == key; });
    };

    if (_Tab == MCTab::Mechs)
    {
        std::erase_if(_MechLooks, [&listed](const auto& look) { return !listed(look.first); });
    }
    else if (_Tab == MCTab::Vehicles)
    {
        std::erase_if(_VehicleLooks, [&listed](const auto& look) { return !listed(look.first); });
    }
}

const MCClassicInventory::MCMechLook& MCClassicInventory::LookOf(const MCLogMech& mech)
{
    const auto found = _MechLooks.find(&mech);

    if (found != _MechLooks.end())
    {
        return found->second;
    }

    return _MechLooks.emplace(&mech, LookNow(mech)).first->second;
}

MCClassicInventory::MCMechLook MCClassicInventory::LookNow(const MCLogMech& mech)
{
    MCMechLook look;

    for (int32_t location = 0; location < MechLocations; ++location)
    {
        look.States[static_cast<size_t>(location)] = MCLogistics::MechBodyLocState(mech, location);
    }

    // Not held to the bar's height (release 12's): the box cuts it.
    look.Bar = static_cast<int32_t>(static_cast<double>(mech.BattleRating) / MostRating * BarPixels);
    return look;
}

const MCClassicInventory::MCVehicleLook& MCClassicInventory::LookOf(const MCLogVehicle& vehicle)
{
    const auto found = _VehicleLooks.find(&vehicle);

    if (found != _VehicleLooks.end())
    {
        return found->second;
    }

    MCVehicleLook look;

    for (int32_t location = 0; location < VehicleLocations; ++location)
    {
        look[static_cast<size_t>(location)] = MCLogistics::VehicleBodyLocState(vehicle, location);
    }

    return _VehicleLooks.emplace(&vehicle, look).first->second;
}

void MCClassicInventory::ShowDetails(const MCRow& row)
{
    // Release 12's rows blanked the box in the tab's art first (DrawBlankInvInfoBlock(-1)).
    _InfoArt = _Tab;
    MCDetails details;

    if (row.Mech != nullptr)
    {
        details.Mech = row.Mech;
        details.MechLook = LookOf(*row.Mech);
    }
    else if (row.Vehicle != nullptr)
    {
        details.Vehicle = row.Vehicle;
        details.VehicleLook = LookOf(*row.Vehicle);
    }
    else
    {
        details.Warrior = row.Warrior;
        details.Part = row.Part;
    }

    _Details = std::move(details);
}

void MCClassicInventory::ShowRepairMech(const std::shared_ptr<MCLogMech>& mech, const MCMechLook& look)
{
    _InfoArt = MCTab::Mechs;
    _Details = MCDetails{.Mech = mech, .MechLook = look, .Well = false};
}

void MCClassicInventory::ShowRepairItem(const std::shared_ptr<MCLogInventoryItem>& part)
{
    _InfoArt = MCTab::Components;
    _Details = MCDetails{.Part = part};
}

bool MCClassicInventory::InPane(int x, int y) const
{
    return x >= MCClassicTokens::InventoryList::Left && x < PaneRight() && y >= MCClassicTokens::InventoryList::Top &&
           y < MCClassicTokens::InventoryList::Top + MCClassicTokens::InventoryList::Height;
}

bool MCClassicInventory::OnColumn(int x) const
{
    return x > PaneRight() - MCClassicTokens::Scroll::SliderWidth;
}

bool MCClassicInventory::OverInside(int x, int y) const
{
    return MCClassicTokens::InventoryList::Left < x && x < MCClassicTokens::InventoryList::Left + ViewWidth() &&
           MCClassicTokens::InventoryList::Top < y &&
           y < MCClassicTokens::InventoryList::Top + MCClassicTokens::InventoryList::Height;
}

std::optional<MCClassicInventory::MCRow> MCClassicInventory::RowAt(int x, int y, bool press) const
{
    // On a wide stage each row is as much wider as the list.
    const MCClassicParts::MCListPlace place{.Left = MCClassicTokens::InventoryList::Left,
                                            .Top = MCClassicTokens::InventoryList::Top,
                                            .ContentWidth = ViewWidth(),
                                            .RowWidth = MCClassicTokens::InventoryList::RowWidth + _Host.LeftExtra(),
                                            .RowHeight = MCClassicTokens::InventoryList::RowHeight};
    const std::vector<MCRow> rows = Rows();
    int top = 0;
    const std::optional<size_t> at = MCClassicParts::ListRowAt(place, _Scroll, rows.size(), x, y, press, top);
    return at.has_value() ? std::optional<MCRow>(rows[*at]) : std::nullopt;
}

void MCClassicInventory::PaintRowArt(MCPainter& painter, std::string_view art) const
{
    // On a wide stage as much wider as the list, its words and icon at 1998's places.
    if (const int extra = _Host.LeftExtra(); extra > 0)
    {
        painter.PictureWidened(0, 0, RowArtWidth, RowArtHeight, art, extra,
                               {.Bottom = RowArtHeight, .SliceLeft = RowSliceLeft, .SliceWidth = RowSliceWidth});
        return;
    }

    painter.Picture(0, 0, RowArtWidth, RowArtHeight, art);
}

void MCClassicInventory::PaintRow(MCPainter& painter, const MCRow& row)
{
    // Release 12's DrawRow of each kind, at the painter's (0, 0).
    if (row.Part != nullptr)
    {
        const MCLogInventoryItem& part = *row.Part;
        const MCMasterComponent& component = MasterComponentList[part.MasterID];
        PaintRowArt(painter, RowArtOf(part));
        painter.Text(NameLeft, NameTop, *YellowDropFont, component.Name);
        painter.Text(NameLeft, LineTop, *BlueDropFont, GameString(InventoryString));
        painter.Picture(SquareLeft, SquareTop, SquareSize, SquareSize, std::format(ComponentPicture, part.RangeIndex));

        if (component.TechBase == ClanTech)
        {
            const float range = component.WeaponRange[3];
            const uint8_t colour = range < ShortRange ? ShortStripe : range < MediumRange ? MediumStripe : LongStripe;

            for (const auto& [x, top] : ClanMark)
            {
                painter.Line(x, top, x, ClanMarkBottom, colour);
            }
        }

        painter.Text(CountLeft, LineTop, *BlueDropFont, std::to_string(part.Count));
        return;
    }

    PaintRowArt(painter, RowArt);

    if (row.Warrior != nullptr)
    {
        const MCLogWarrior& warrior = *row.Warrior;
        painter.Picture(SquareLeft, SquareTop, SquareSize, SquareSize, MCClassicParts::PortraitSource(warrior.Picture));
        painter.Text(NameLeft, NameTop, *YellowDropFont, warrior.Callsign);
        painter.Text(NameLeft, LineTop, *BlueDropFont,
                     std::format("{} {}", RankName(warrior.Rank), GameString(MechWarriorString)));
        return;
    }

    MCPainter diagram = painter.Clipped(DiagramLeft, DiagramTop, DiagramWidth, DiagramHeight);

    if (row.Mech != nullptr)
    {
        const MCLogMech& mech = *row.Mech;
        painter.Text(NameLeft, NameTop, *YellowDropFont, mech.FileName);
        painter.Text(NameLeft, LineTop, *BlueDropFont,
                     MCFormatPrintf(GameString(MechLineString).c_str(), static_cast<double>(mech.CurTonnage),
                                    mech.WeightClassName.c_str()));
        const MCMechLook& look = LookOf(mech);
        diagram.Fill(DiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, Black);
        diagram.Picture(DiagramLeft + MechOutlineLeft, DiagramTop, OutlineWidth, OutlineHeight,
                        OutlineOf(true, mech.NameIndex, look.States, MCRmlArt::AsReleased));
        diagram.Line(DiagramLeft, DiagramTop + BarBottom, DiagramLeft, DiagramTop + BarBottom - look.Bar, BarMid);
        diagram.Line(DiagramLeft + 1, DiagramTop + BarBottom, DiagramLeft + 1, DiagramTop + BarBottom - look.Bar,
                     BarMid);
        return;
    }

    if (row.Vehicle != nullptr)
    {
        const MCLogVehicle& vehicle = *row.Vehicle;
        painter.Text(NameLeft, NameTop, *YellowDropFont, vehicle.FileName);
        painter.Text(NameLeft, LineTop, *BlueDropFont,
                     MCFormatPrintf(GameString(VehicleLineString).c_str(), static_cast<double>(vehicle.CurTonnage),
                                    vehicle.WeightClassName.c_str()));
        diagram.Fill(DiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, Black);
        diagram.Picture(DiagramLeft, DiagramTop, OutlineWidth, OutlineHeight,
                        OutlineOf(false, vehicle.NameIndex, LookOf(vehicle), MCRmlArt::AsReleased));
    }
}

void MCClassicInventory::PaintList(MCPainter& painter)
{
    // The content's height follows the rows (a sale, a purchase), where it was scrolled to.
    const std::vector<MCRow> rows = Rows();
    _Scroll.SetRowHeight(rows.empty() ? 0 : MCClassicTokens::InventoryList::RowHeight);

    if (const int content = ContentHeightOf(rows.size()); content != _Scroll.ContentHeight())
    {
        _Scroll.Show(content, true);
    }

    const int viewWidth = ViewWidth();
    MCPainter view =
        painter
            .Clipped(MCClassicTokens::InventoryList::Left, MCClassicTokens::InventoryList::Top, viewWidth,
                     MCClassicTokens::InventoryList::Height)
            .At(MCClassicTokens::InventoryList::Left, MCClassicTokens::InventoryList::Top - _Scroll.Offset());
    view.Fill(0, _Scroll.Offset(), viewWidth, MCClassicTokens::InventoryList::Height, Black);

    for (size_t at = 0; at < rows.size(); ++at)
    {
        const int top = static_cast<int>(at) * MCClassicTokens::InventoryList::RowHeight;

        if (top + MCClassicTokens::InventoryList::RowHeight > _Scroll.Offset() &&
            top < _Scroll.Offset() + MCClassicTokens::InventoryList::Height)
        {
            MCPainter row = view.At(0, top);
            PaintRow(row, rows[at]);

            if (_Greyed && _Greyed(rows[at]))
            {
                row.Shade(0, 0, MCClassicTokens::InventoryList::RowWidth + _Host.LeftExtra(),
                          MCClassicTokens::InventoryList::RowHeight);
            }
        }
    }

    MCClassicParts::PaintColumn(painter, MCClassicTokens::InventoryList::Left + viewWidth,
                                MCClassicTokens::InventoryList::Top, MCClassicTokens::InventoryList::Height, _Scroll);
}

void MCClassicInventory::PaintIcon(MCPainter& painter, const MCRow& row)
{
    painter.Fill(0, 0, MCClassicTokens::Tile::IconSize, MCClassicTokens::Tile::IconSize, Black);
    MCPainter drawn = painter.At(-IconFromRowX, -IconFromRowY);
    PaintRow(drawn, row);
}

void MCClassicInventory::PaintAll(MCPainter& painter) const
{
    // A copy, its tab and box changed as the player's presses and pointing would change them.
    MCClassicInventory scratch = *this;
    scratch._Lifted.reset();

    for (size_t tab = 0; tab < Tabs; ++tab)
    {
        scratch._Tab = static_cast<MCTab>(tab);
        scratch.Blank(scratch._Tab);
        scratch.PaintInfo(painter);

        for (const MCRow& row : scratch.Rows())
        {
            scratch.PaintRow(painter, row);
            scratch.ShowDetails(row);
            scratch.PaintInfo(painter);
        }
    }
}

void MCClassicInventory::PaintPicture(MCPainter& painter, std::string_view picture) const
{
    const int extra = _Host.LeftExtra();
    const std::array<MCPainter::MCStretch, 2> bar = {
        {{.SliceLeft = TickerSlice.SliceLeft, .SliceWidth = TickerSlice.SliceWidth, .Extra = extra},
         {.SliceLeft = LabelSlice.SliceLeft, .SliceWidth = LabelSlice.SliceWidth, .Extra = _Host.Extra() - extra}}};
    painter.PictureStretched(0, 0, PictureWidth, PictureHeight, picture, 0, MCClassicTokens::Screen::PaneTop, bar);
    // Below the bar's row, the left column alone: the right part is drawn on its own (PaintPanePicture).
    MCPainter left = painter.Clipped(0, MCClassicTokens::Screen::PaneTop, MCClassicTokens::Screen::PaneLeft + extra,
                                     PictureHeight - MCClassicTokens::Screen::PaneTop);
    left.PictureInBands(PictureWidth, PictureHeight, picture, extra, MCClassicTokens::InventoryList::PageBands);
}

void MCClassicInventory::PaintPanePicture(MCPainter& pane, std::string_view picture)
{
    pane.Clipped(MCClassicTokens::Screen::PaneLeft, MCClassicTokens::Screen::PaneTop,
                 PictureWidth - MCClassicTokens::Screen::PaneLeft, PictureHeight - MCClassicTokens::Screen::PaneTop)
        .Picture(0, 0, PictureWidth, PictureHeight, picture);
}

void MCClassicInventory::PaintInfo(MCPainter& painter) const
{
    // On a wide stage the tabs move right with the column, and INVENTORY INFORMATION's box is as much wider (what it
    // shows stays at its 1998 place).
    const int extra = _Host.LeftExtra();
    painter.Picture(HeaderLeft + extra, HeaderTop, HeaderWidth, HeaderHeight, HeaderArt[static_cast<size_t>(_Tab)]);

    if (!_InfoArt.has_value())
    {
        return;
    }

    const std::string_view info = InfoArt[static_cast<size_t>(*_InfoArt)];

    if (extra > 0)
    {
        painter.PictureWidened(InfoLeft, InfoTop, InfoWidth, InfoHeight, info, extra, InfoBand);
    }
    else
    {
        painter.Picture(InfoLeft, InfoTop, InfoWidth, InfoHeight, info);
    }

    if (!_Details.has_value())
    {
        return;
    }

    const auto write = [&painter](int x, int y, std::string_view text) { painter.Text(x, y, *YellowDropFont, text); };
    // A unit's square: the row's well as its art has it, the row's diagram over it.
    const auto square = [&painter]
    { return painter.Clipped(DetailsSquareLeft, DetailsSquareTop, SquareSize, SquareSize); };

    if (const std::shared_ptr<MCLogMech> mech = _Details->Mech.lock(); mech != nullptr)
    {
        MCPainter well = square();

        if (_Details->Well)
        {
            well.Picture(DetailsSquareLeft - SquareLeft, DetailsSquareTop - SquareTop, RowArtWidth, RowArtHeight,
                         RowArt);
        }

        if (_Details->MechLook.has_value())
        {
            const int left = DetailsSquareLeft + DiagramLeft - SquareLeft;
            const int top = DetailsSquareTop;
            well.Fill(left, top, DiagramWidth, DiagramHeight, Black);
            well.Picture(left + MechOutlineLeft, top, OutlineWidth, OutlineHeight,
                         OutlineOf(true, mech->NameIndex, _Details->MechLook->States,
                                   _Details->Well ? MCRmlArt::AsReleased : MCRmlArt::AsReleasedPixels));
            well.Line(left, top + BarBottom, left, top + BarBottom - _Details->MechLook->Bar, BarMid);
            well.Line(left + 1, top + BarBottom, left + 1, top + BarBottom - _Details->MechLook->Bar, BarMid);
        }

        write(DetailsLeft, DetailsRows[0],
              std::format("{:.0f} {}", mech->CurTonnage, GameString(TonsString, TonsBuffer)));
        write(DetailsLeft, DetailsRows[1], mech->WeightClassName);
        write(DetailsRight, DetailsRows[0], mech->ChassisClassName);
        write(DetailsRight, DetailsRows[1], mech->ExtraName1);
        write(DetailsRight, DetailsRows[2], mech->ExtraName2);
        write(DetailsLeft, DetailsRows[2], std::format("{} m/s", mech->MaxRunSpeed));
        MCClassicParts::PaintDescription(painter, mech->Description, DescriptionLeft, DescriptionTop, DescriptionWidth,
                                         DescriptionHeight);
        return;
    }

    if (const std::shared_ptr<MCLogVehicle> vehicle = _Details->Vehicle.lock(); vehicle != nullptr)
    {
        MCPainter well = square();
        well.Picture(DetailsSquareLeft - SquareLeft, DetailsSquareTop - SquareTop, RowArtWidth, RowArtHeight, RowArt);

        if (_Details->VehicleLook.has_value())
        {
            const int left = DetailsSquareLeft + DiagramLeft - SquareLeft;
            well.Fill(left, DetailsSquareTop, DiagramWidth, DiagramHeight, Black);
            well.Picture(left, DetailsSquareTop, OutlineWidth, OutlineHeight,
                         OutlineOf(false, vehicle->NameIndex, *_Details->VehicleLook, MCRmlArt::AsReleased));
        }

        write(DetailsLeft, DetailsRows[0], std::format("{:.0f} {}", vehicle->CurTonnage, GameString(TonsString)));
        write(DetailsLeft, DetailsRows[1], vehicle->WeightClassName);
        write(VehicleArmorLeft, DetailsRows[0], vehicle->ArmorClassName);
        write(DetailsLeft, DetailsRows[2], std::format("{} m/s", vehicle->MaxMoveSpeed));
        MCClassicParts::PaintDescription(painter, vehicle->Description, DescriptionLeft, DescriptionTop,
                                         DescriptionWidth, DescriptionHeight);
        return;
    }

    if (const std::shared_ptr<MCLogWarrior> warrior = _Details->Warrior.lock(); warrior != nullptr)
    {
        for (const auto& [skill, top] : PilotSkills)
        {
            MCClassicParts::PaintSkillBar(painter, warrior->Skills[skill], PilotSkillLeft, top, SkillWidth);
        }

        painter.Picture(PortraitLeft, PortraitTop, SquareSize, SquareSize,
                        MCClassicParts::PortraitSource(warrior->Picture));
        write(RankLeft, RankTop, RankName(warrior->Rank));
        // A pip a point of health, a part point too.
        MCClassicParts::PaintPips(painter, PipLeft, PipTop, static_cast<int>(std::ceil(warrior->Health)));
        MCClassicParts::PaintDescription(painter, warrior->Description, PilotDescriptionLeft, PilotDescriptionTop,
                                         DescriptionWidth, PilotDescriptionHeight);
        return;
    }

    if (const std::shared_ptr<MCLogInventoryItem> part = _Details->Part.lock(); part != nullptr)
    {
        const MCStore::MCComponentTexts texts = MCStore::ComponentTexts(part->MasterID);
        painter.Picture(DetailsSquareLeft, DetailsSquareTop, SquareSize, SquareSize,
                        std::format(ComponentPicture, part->RangeIndex));
        write(DetailsLeft, DetailsRows[2], texts.Range);
        write(DetailsLeft, DetailsRows[1], texts.Damage);
        write(DetailsLeft, DetailsRows[0], texts.Recycle);
        MCClassicParts::PaintDescription(painter, part->Description, DescriptionLeft, DescriptionTop,
                                         ComponentDescriptionWidth, DescriptionHeight);
    }
}
