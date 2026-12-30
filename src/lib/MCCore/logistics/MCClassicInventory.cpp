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
#include "sprite/MCHdArt.h"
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
    using namespace MCClassicTokens::Inventory;

    using MCTab = MCClassicInventory::MCTab;

    /// <summary>The tabs' header (lscdw*) and INVENTORY INFORMATION's blank box (lscii*), by tab.</summary>
    constexpr std::array<std::string_view, MCClassicInventory::Tabs> HeaderArt = {
        "art:logart/lscdwm", "art:logart/lscdwp", "art:logart/lscdwc", "art:logart/lscdwv"};
    constexpr std::array<std::string_view, MCClassicInventory::Tabs> InfoArt = {
        "art:logart/lsciim", "art:logart/lsciip", "art:logart/lsciic", "art:logart/lsciiv"};

    /// <summary>A row's art (invblock, the components' by range) and its square well's picture.</summary>
    constexpr std::string_view RowArt = "art:logart/invblock";
    constexpr std::string_view ShortRowArt = "art:logart/greeninv";
    constexpr std::string_view MediumRowArt = "art:logart/blueinv";
    constexpr std::string_view LongRowArt = "art:logart/redinv";
    constexpr std::string_view ComponentPicture = "art:logart/lscicc{:02}";
    constexpr uint32_t MechLineString = 0x4e;
    constexpr uint32_t VehicleLineString = 0x53;
    constexpr uint32_t MechWarriorString = 0x287;
    constexpr uint32_t InventoryString = 0x37d;
    constexpr uint32_t FirstRank = 0x70;
    constexpr int32_t Ranks = 4;
    constexpr uint32_t TonsString = 0x6e;
    constexpr int StringBuffer = 0xfe;
    constexpr int TonsBuffer = 0x1e;

    // A row's diagram: its keyed view, the outline's place in it, the rating bar (their places: MCClassicTokens::Inventory).
    constexpr int MechLocations = 8;
    constexpr int VehicleLocations = 5;

    /// <summary>A clan component's mark is in its range's colour (its places: MCClassicTokens::Inventory).</summary>
    constexpr int ClanTech = 1;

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

    /// <summary>A row's art at the painter's (0, 0), <paramref name="extra"/> pixels wider, its words' and icon's part 1998's.</summary>
    void PaintRowArt(MCPainter& painter, std::string_view art, int extra)
    {
        if (extra > 0)
        {
            painter.PictureWidened(0, 0, RowArtWidth, RowArtHeight, art, extra,
                                   {.Bottom = RowArtHeight, .SliceLeft = RowSliceLeft, .SliceWidth = RowSliceWidth});
            return;
        }

        painter.Picture(0, 0, RowArtWidth, RowArtHeight, art);
    }
}

const void* MCClassicInventory::MCRow::Key() const
{
    return Mech != nullptr      ? static_cast<const void*>(Mech.get())
           : Warrior != nullptr ? static_cast<const void*>(Warrior.get())
           : Part != nullptr    ? static_cast<const void*>(Part.get())
                                : static_cast<const void*>(Vehicle.get());
}

std::optional<MCClassicInventory::MCTab> MCClassicInventory::MCRow::Kind() const
{
    return Mech != nullptr      ? std::optional(MCTab::Mechs)
           : Warrior != nullptr ? std::optional(MCTab::Pilots)
           : Part != nullptr    ? std::optional(MCTab::Components)
           : Vehicle != nullptr ? std::optional(MCTab::Vehicles)
                                : std::nullopt;
}

MCClassicInventory::MCClassicInventory(const MCClassicHost& host)
    : _Host(host), _Scroll(MCClassicTokens::InventoryList::Height)
{
}

int MCClassicInventory::ContentHeightOf(size_t rows) const
{
    return std::max(static_cast<int>(rows) * MCClassicTokens::InventoryList::RowHeight, Height());
}

void MCClassicInventory::SetUp(MCTab tab, bool resetScroll, bool blank)
{
    _Host.Open().Kind = static_cast<int>(tab);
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
            for (std::shared_ptr<MCLogInventoryItem>& part : log->ComponentInventory->Listed())
            {
                if (!lifted(part.get()))
                {
                    rows.push_back(MCRow{.Part = std::move(part)});
                }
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

    if (_Out)
    {
        std::erase_if(rows, [this](const MCRow& row) { return _Out(row) > 0 && LeftOf(row) < 1; });
    }

    return rows;
}

int32_t MCClassicInventory::CountOf(const MCRow& row)
{
    return row.Part != nullptr ? row.Part->Count : 1;
}

void MCClassicInventory::Refresh(bool resetScroll)
{
    const std::vector<MCRow> rows = Rows();
    _Scroll.SetPaneHeight(Height());
    _Scroll.Show(ContentHeightOf(rows.size()), !resetScroll);
    _Scroll.SetRowHeight(rows.empty() ? 0 : MCClassicTokens::InventoryList::RowHeight);
}

MCClassicInventory::MCMechLook MCClassicInventory::LookNow(const MCLogMech& mech)
{
    MCMechLook look;

    for (int32_t location = 0; location < MechLocations; ++location)
    {
        look.States[static_cast<size_t>(location)] = MCLogistics::MechBodyLocState(mech, location);
    }

    // Not held to the bar's height (release 12's): the box cuts it.
    look.Bar = static_cast<int32_t>(static_cast<double>(mech.BattleRating) / MostRating * DiagramBarPixels);
    return look;
}

MCClassicInventory::MCVehicleLook MCClassicInventory::LookNow(const MCLogVehicle& vehicle)
{
    MCVehicleLook look;

    for (int32_t location = 0; location < VehicleLocations; ++location)
    {
        look[static_cast<size_t>(location)] = MCLogistics::VehicleBodyLocState(vehicle, location);
    }

    return look;
}

void MCClassicInventory::ShowDetails(const MCRow& row)
{
    // Release 12's rows blanked the box in the tab's art first (DrawBlankInvInfoBlock(-1)). TRADE's other lists have
    // things of every kind, whichever tab is open.
    _InfoArt = row.Kind().value_or(_Tab);
    _Details = MCDetails{.Mech = row.Mech, .Warrior = row.Warrior, .Part = row.Part, .Vehicle = row.Vehicle};
}

void MCClassicInventory::ShowRepairMech(const std::shared_ptr<MCLogMech>& mech)
{
    _InfoArt = MCTab::Mechs;
    _Details = MCDetails{.Mech = mech, .Well = false};
}

void MCClassicInventory::ShowRepairItem(const std::shared_ptr<MCLogInventoryItem>& part)
{
    _InfoArt = MCTab::Components;
    _Details = MCDetails{.Part = part};
}

bool MCClassicInventory::InPane(int x, int y) const
{
    return x >= MCClassicTokens::InventoryList::Left && x < PaneRight() && y >= Top() && y < Top() + Height();
}

bool MCClassicInventory::OverHover(int x, int y) const
{
    MCClassicTokens::MCZone hover = MCClassicTokens::InventoryList::Hover.Widened(_Host.LeftExtra());
    hover.Top += _Host.RowsDown();
    return hover.Holds(x, y);
}

std::optional<size_t> MCClassicInventory::TabAt(std::span<const MCClassicTokens::MCZone, Tabs> zones, int x,
                                                int y) const
{
    const int row =
        HeaderTop + MCClassicParts::UnfoldedRow(y - HeaderTop - _Host.RowsDown(), _Host.Folded(HeaderFolds));
    const auto at =
        std::ranges::find_if(zones, [column = x - _Host.LeftExtra(), row](const MCClassicTokens::MCZone& zone)
                             { return zone.Holds(column, row); });
    return at != zones.end() ? std::optional(static_cast<size_t>(at - zones.begin())) : std::nullopt;
}

bool MCClassicInventory::OnColumn(int x) const
{
    return x > PaneRight() - MCClassicTokens::Scroll::SliderWidth;
}

bool MCClassicInventory::OverInside(int x, int y) const
{
    return MCClassicTokens::InventoryList::Left < x && x < MCClassicTokens::InventoryList::Left + ViewWidth() &&
           Top() < y && y < Top() + Height();
}

std::optional<MCClassicInventory::MCRow> MCClassicInventory::RowAt(int x, int y, bool press) const
{
    // On a wide stage each row is as much wider as the list.
    const MCClassicParts::MCListPlace place{.Left = MCClassicTokens::InventoryList::Left,
                                            .Top = Top(),
                                            .ContentWidth = ViewWidth(),
                                            .RowWidth = MCClassicTokens::InventoryList::RowWidth + _Host.LeftExtra(),
                                            .RowHeight = MCClassicTokens::InventoryList::RowHeight};
    const std::vector<MCRow> rows = Rows();
    int top = 0;
    const std::optional<size_t> at = MCClassicParts::ListRowAt(place, _Scroll, rows.size(), x, y, press, top);
    return at.has_value() ? std::optional<MCRow>(rows[*at]) : std::nullopt;
}

void MCClassicInventory::PaintRow(MCPainter& painter, const MCRow& row, int extra, int32_t count)
{
    // Release 12's DrawRow of each kind, at the painter's (0, 0).
    if (row.Part != nullptr)
    {
        const MCLogInventoryItem& part = *row.Part;
        const MCMasterComponent& component = MasterComponentList[part.MasterID];
        PaintRowArt(painter, RowArtOf(part), extra);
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

        painter.Text(CountLeft, LineTop, *BlueDropFont, std::to_string(count));
        return;
    }

    PaintRowArt(painter, RowArt, extra);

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
        const MCMechLook look = LookNow(mech);
        diagram.Fill(DiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, Black);
        diagram.Picture(DiagramLeft + MechOutlineLeft, DiagramTop, OutlineWidth, OutlineHeight,
                        OutlineOf(true, mech.NameIndex, look.States, MCRmlArt::AsReleased));
        diagram.Line(DiagramLeft, DiagramTop + DiagramBarBottom, DiagramLeft, DiagramTop + DiagramBarBottom - look.Bar,
                     BarMid);
        diagram.Line(DiagramLeft + 1, DiagramTop + DiagramBarBottom, DiagramLeft + 1,
                     DiagramTop + DiagramBarBottom - look.Bar, BarMid);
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
                        OutlineOf(false, vehicle.NameIndex, LookNow(vehicle), MCRmlArt::AsReleased));
    }
}

void MCClassicInventory::PaintList(MCPainter& painter)
{
    // The content's height follows the rows (a sale, a purchase), where it was scrolled to.
    const std::vector<MCRow> rows = Rows();
    _Scroll.SetPaneHeight(Height());
    _Scroll.SetRowHeight(rows.empty() ? 0 : MCClassicTokens::InventoryList::RowHeight);

    if (const int content = ContentHeightOf(rows.size()); content != _Scroll.ContentHeight())
    {
        _Scroll.Show(content, true);
    }

    const int viewWidth = ViewWidth();
    MCPainter view = painter.Clipped(MCClassicTokens::InventoryList::Left, Top(), viewWidth, Height())
                         .At(MCClassicTokens::InventoryList::Left, Top() - _Scroll.Offset());
    view.Fill(0, _Scroll.Offset(), viewWidth, Height(), Black);

    for (size_t at = 0; at < rows.size(); ++at)
    {
        const int top = static_cast<int>(at) * MCClassicTokens::InventoryList::RowHeight;

        if (top + MCClassicTokens::InventoryList::RowHeight > _Scroll.Offset() && top < _Scroll.Offset() + Height())
        {
            MCPainter row = view.At(0, top);
            // On a wide stage as much wider as the list.
            PaintRow(row, rows[at], _Host.LeftExtra(), LeftOf(rows[at]));

            if (_Greyed && _Greyed(rows[at]))
            {
                row.Shade(0, 0, MCClassicTokens::InventoryList::RowWidth + _Host.LeftExtra(),
                          MCClassicTokens::InventoryList::RowHeight);
            }
        }
    }

    MCClassicParts::PaintColumn(painter, MCClassicTokens::InventoryList::Left + viewWidth, Top(), Height(), _Scroll);
}

void MCClassicInventory::PaintIcon(MCPainter& painter, const MCRow& row)
{
    painter.Fill(0, 0, MCClassicTokens::Tile::IconSize, MCClassicTokens::Tile::IconSize, Black);
    MCPainter drawn = painter.At(-IconFromRowX, -IconFromRowY);
    PaintRow(drawn, row, 0, CountOf(row));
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
            PaintRow(painter, row, _Host.LeftExtra(), CountOf(row));
            scratch.ShowDetails(row);
            scratch.PaintInfo(painter);
        }
    }
}

void MCClassicInventory::PaintPicture(MCPainter& painter, std::string_view picture, MCRmlArt::MCRetailPage retail) const
{
    const int extra = _Host.LeftExtra();
    const std::array<MCPainter::MCStretch, 2> bar = {
        {{.SliceLeft = TickerSlice.SliceLeft, .SliceWidth = TickerSlice.SliceWidth, .Extra = extra},
         {.SliceLeft = LabelSlice.SliceLeft, .SliceWidth = LabelSlice.SliceWidth, .Extra = _Host.Extra() - extra}}};
    painter.PictureStretched(0, 0, ScreenWidth, ScreenHeight, picture, 0, MCClassicTokens::Screen::PaneTop, bar);
    painter.WidePiece(0, 0, picture, extra, TickerBand, retail);
    painter.WidePiece(extra, 0, picture, _Host.Extra() - extra, LabelBand, retail);
    // Below the bar's row, the left column alone: the right part is drawn on its own (PaintPanePicture).
    MCPainter left = painter.Clipped(0, MCClassicTokens::Screen::PaneTop, MCClassicTokens::Screen::PaneLeft + extra,
                                     ScreenHeight - MCClassicTokens::Screen::PaneTop);
    MCClassicParts::PaintLowered(left, MCClassicTokens::Screen::PaneLeft + extra, _Host.RowsDown(),
                                 [&](MCPainter& column)
                                 {
                                     column.PictureInBands(ScreenWidth, ScreenHeight, picture, extra,
                                                           MCClassicTokens::InventoryList::PageBands, retail);
                                 });
}

void MCClassicInventory::PaintPanePicture(MCPainter& pane, std::string_view picture)
{
    pane.Clipped(MCClassicTokens::Screen::PaneLeft, MCClassicTokens::Screen::PaneTop,
                 ScreenWidth - MCClassicTokens::Screen::PaneLeft, ScreenHeight - MCClassicTokens::Screen::PaneTop)
        .Picture(0, 0, ScreenWidth, ScreenHeight, picture);
}

void MCClassicInventory::PaintInfo(MCPainter& painter) const
{
    // On a wide stage the tabs move right with the column, and INVENTORY INFORMATION's box is as much wider (what it
    // shows stays at its 1998 place).
    const int extra = _Host.LeftExtra();
    MCClassicParts::PaintFolded(painter, HeaderLeft + extra, HeaderTop + _Host.RowsDown(), HeaderWidth, HeaderHeight,
                                HeaderArt[static_cast<size_t>(_Tab)], _Host.Folded(HeaderFolds));

    if (!_InfoArt.has_value())
    {
        return;
    }

    const std::string_view info = InfoArt[static_cast<size_t>(*_InfoArt)];

    if (extra > 0 && extra <= StoneWidth - StoneFeather)
    {
        // The box widened by its slices, the stone over the extra width, then its edge.
        // Port-only (the user's, 13 Dec): the box's own stone (a fan campaign's box's), the app's on retail's, else none:
        // the box's own slices show.
        const int stoneLeft = InfoLeft + StoneAt - StoneFeather;
        painter.PictureWidened(InfoLeft, InfoTop, InfoWidth, InfoHeight, info, extra, InfoBand);
        const std::string stone =
            MCRmlArt::WideSource(MCRmlArt::MCWide{.Top = InfoBand.Top,
                                                  .Width = StoneWidth,
                                                  .Height = InfoHeight,
                                                  .Retail = RetailInfoPictures[static_cast<size_t>(*_InfoArt)],
                                                  .AppPiece = std::string(StoneArt),
                                                  .Page = std::string(info)});
        painter.Clipped(stoneLeft, InfoTop, StoneFeather + extra, InfoHeight)
            .Picture(stoneLeft, InfoTop, StoneWidth, InfoHeight, stone);
        painter.Clipped(InfoLeft + StoneAt + extra, InfoTop, InfoWidth - StoneAt, InfoHeight)
            .Picture(InfoLeft + extra, InfoTop, InfoWidth, InfoHeight, info);
    }
    else if (extra > 0)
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

        const MCMechLook look = LookNow(*mech);
        const int left = DetailsSquareLeft + DiagramLeft - SquareLeft;
        const int top = DetailsSquareTop;
        well.Fill(left, top, DiagramWidth, DiagramHeight, Black);
        well.Picture(left + MechOutlineLeft, top, OutlineWidth, OutlineHeight,
                     OutlineOf(true, mech->NameIndex, look.States,
                               _Details->Well ? MCRmlArt::AsReleased : MCRmlArt::AsReleasedPixels));
        well.Line(left, top + DiagramBarBottom, left, top + DiagramBarBottom - look.Bar, BarMid);
        well.Line(left + 1, top + DiagramBarBottom, left + 1, top + DiagramBarBottom - look.Bar, BarMid);
        write(DetailsLeft, DetailsRows[0],
              std::format("{:.0f} {}", mech->CurTonnage, GameString(TonsString, TonsBuffer)));
        write(DetailsLeft, DetailsRows[1], mech->WeightClassName);
        write(DetailsRight, DetailsRows[0], mech->ChassisClassName);
        write(DetailsRight, DetailsRows[1], mech->ExtraName1);
        write(DetailsRight, DetailsRows[2], mech->ExtraName2);
        write(DetailsLeft, DetailsRows[2], std::format("{} m/s", mech->MaxRunSpeed));
        // Port-only (the user's, 9 Dec): the descriptions wrap as much wider as the box on a wide stage.
        MCClassicParts::PaintDescription(painter, mech->Description, DescriptionLeft, DescriptionTop,
                                         DescriptionWidth + extra, DescriptionHeight);
        return;
    }

    if (const std::shared_ptr<MCLogVehicle> vehicle = _Details->Vehicle.lock(); vehicle != nullptr)
    {
        MCPainter well = square();
        well.Picture(DetailsSquareLeft - SquareLeft, DetailsSquareTop - SquareTop, RowArtWidth, RowArtHeight, RowArt);
        const int left = DetailsSquareLeft + DiagramLeft - SquareLeft;
        well.Fill(left, DetailsSquareTop, DiagramWidth, DiagramHeight, Black);
        well.Picture(left, DetailsSquareTop, OutlineWidth, OutlineHeight,
                     OutlineOf(false, vehicle->NameIndex, LookNow(*vehicle), MCRmlArt::AsReleased));
        write(DetailsLeft, DetailsRows[0], std::format("{:.0f} {}", vehicle->CurTonnage, GameString(TonsString)));
        write(DetailsLeft, DetailsRows[1], vehicle->WeightClassName);
        write(VehicleArmorLeft, DetailsRows[0], vehicle->ArmorClassName);
        write(DetailsLeft, DetailsRows[2], std::format("{} m/s", vehicle->MaxMoveSpeed));
        MCClassicParts::PaintDescription(painter, vehicle->Description, DescriptionLeft, DescriptionTop,
                                         DescriptionWidth + extra, DescriptionHeight);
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
                                         DescriptionWidth + extra, PilotDescriptionHeight);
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
                                         ComponentDescriptionWidth + extra, DescriptionHeight);
    }
}
