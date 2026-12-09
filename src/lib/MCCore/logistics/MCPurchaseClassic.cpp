#include "stdafx.h"
#include "logistics/MCPurchaseClassic.h"
#include "MCPort.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCPurMechList.h"
#include "logistics/MCPurPilotList.h"
#include "logistics/MCPurVehicleList.h"
#include "logistics/MCStore.h"
#include "logistics/MCUnitLimits.h"
#include "main/MCGameStrings.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "object/MCMasterComponent.h"
#include "sound/MCSoundSystem.h"
#include "ui/MCRmlArt.h"

#include <algorithm>
#include <array>
#include <format>
#include <tuple>
#include <utility>

namespace
{
    using MCTab = MCClassicInventory::MCTab;

    /// <summary>Release 12's palette entries for what PURCHASING painted itself.</summary>
    constexpr uint8_t Black = 0x10;
    constexpr uint8_t BarLight = 0xe3;
    constexpr uint8_t BarMid = 0xe4;
    constexpr uint8_t BarDark = 0xe5;

    /// <summary>
    /// The page's picture (lspbk00), drawn as it is (on a wide stage its left column in bands, its right part on its own:
    /// MCClassicInventory::PaintPicture).
    /// </summary>
    constexpr std::string_view Background = "art:logart/lspbk00";

    /// <summary>The store (its MCListView, Init(0x1aa, 0x1cc, 0xd3, 0x11) over lsrbk01), its rows (0x19a x 0x70).</summary>
    constexpr int StoreLeft = 0xd3;
    constexpr int StoreTop = 0x11;
    constexpr int StoreWidth = 0x1aa;
    constexpr int StoreHeight = 0x1cc;
    constexpr int StoreRowHeight = 0x70;
    constexpr int StoreRowWidth = 0x19a;
    constexpr int StoreContentWidth = StoreWidth - MCClassicParts::MCScroll::SliderWidth;
    /// <summary>The pilots' rows' width after a hire (release 12's RemovePilot).</summary>
    constexpr int NarrowedWidth = StoreWidth - 0x10;
    constexpr std::string_view StoreBackground = "art:logart/lsrbk01";
    constexpr int StoreBackgroundWidth = 412;
    constexpr int StoreBackgroundHeight = 462;
    /// <summary>The store's sort orders that get a row (MCStore::Lists).</summary>
    constexpr std::array<std::string_view, MCClassicInventory::Tabs> RowArt = {
        "art:logart/lspbim00", "art:logart/lspbip00", "art:logart/lspbic00", "art:logart/lspbiv00"};
    constexpr int RowArtWidth = 413;

    /// <summary>A store row's parts (release 12's purchase blocks' DrawRow).</summary>
    constexpr int NameArtLeft = 5;
    constexpr int NameArtTop = 4;
    constexpr int MechNameWidth = 100;
    constexpr int NameArtWidth = 200;
    constexpr int NameArtHeight = 12;
    constexpr int ScaleLeft = 0x13a;
    constexpr int ScaleTop = 6;
    constexpr int ScaleWidth = 14;
    constexpr int ScaleHeight = 100;
    constexpr int PictureLeft = 0xed;
    constexpr int PictureTop = 6;
    constexpr int PictureWidth = 0x4b;
    constexpr int PictureHeight = 100;
    constexpr int SoldOutWipeTop = 5;
    constexpr int SquareLeft = 7;
    constexpr int SquareTop = 0x22;
    constexpr int SquareSize = 0x1e;
    constexpr int MechOutlineLeft = 3;
    constexpr int VehicleOutlineLeft = 9;
    constexpr int OutlineWidth = 0x19;
    constexpr int OutlineHeight = 0x1e;
    constexpr int PilotPortraitTop = 0x26;
    constexpr int PartPictureWidth = 175;
    constexpr int WeaponsLeft = 0x14a;
    constexpr int WeaponsTop = 4;
    constexpr int StockTop = 0x12;
    constexpr int MechStockLeft = 0x29;
    constexpr int PartStockLeft = 0x26;
    constexpr int VehicleStockLeft = 0x25;
    constexpr int PilotCostLeft = 0x1f;
    constexpr int CostLeft = 0x52;
    constexpr int MechTextLeft = 0x51;
    constexpr int TextRight = 0xa7;
    constexpr std::array<int, 3> MechTextRows = {0x23, 0x2c, 0x35};
    constexpr std::array<int, 3> VehicleTextRows = {0x24, 0x2d, 0x36};
    constexpr int DescriptionLeft = 6;
    constexpr int DescriptionTop = 0x44;
    constexpr int VehicleDescriptionTop = 0x43;
    constexpr int PilotDescriptionLeft = 8;
    constexpr int PilotDescriptionTop = 0x48;
    constexpr int DescriptionWidth = 0xc6;
    constexpr int DescriptionHeight = 0x25;
    constexpr int VehicleDescriptionHeight = 0x26;
    constexpr int RankLeft = 0x9a;
    constexpr int RankTop = 0x2a;
    constexpr int SkillLeft = 0x54;
    constexpr int SkillWidth = 0x36;
    constexpr std::array<int, 4> SkillTops = {0x22, 0x2b, 0x34, 0x3d};
    constexpr int PipLeft = 0xe;
    constexpr int PipTop = 0x22;

    /// <summary>A 'Mech row's battle rating bar (80 pixels at 18010, its bottom at y 0x58).</summary>
    constexpr double MostRating = 18010.0;
    constexpr double RatingPixels = 80.0;
    constexpr int BarLeft = 0xda;
    constexpr int BarRight = 0xe0;
    constexpr int BarBottom = 0x58;

    /// <summary>A 'Mech row's variant buttons: their x, and their pictures shown, in stock and sold out.</summary>
    struct MCVariantButton
    {
        int X = 0;
        int Shown = 0;
        int InStock = 0;
        int SoldOut = 0;
    };

    constexpr std::array<MCVariantButton, 3> VariantButtons = {{{0x9a, 4, 1, 7}, {0xac, 5, 2, 8}, {0xbe, 6, 3, 9}}};
    constexpr std::array<size_t, 3> VariantDrawOrder = {0, 2, 1};
    constexpr int VariantTop = 5;
    constexpr int VariantSize = 19;
    constexpr int VariantHeight = 18;
    constexpr std::array<std::string_view, 3> VariantNameArt = {"lspflma", "lspflmw", "lspflmj"};
    constexpr std::array<std::string_view, 3> SoldOutNameArt = {"lspfdma", "lspfdmw", "lspfdmj"};
    /// <summary>The picture's shades: every location whole (release 12's store drew its tables 5 and 0 alone).</summary>
    constexpr std::string_view WholeShades = "1111111111111111";
    constexpr int SoldOutFrame = 0x13;
    constexpr int VehicleSoldOutFrame = 6;
    constexpr std::string_view VehiclePictureFrames = "0,1,2,3,4";
    constexpr std::string_view VehiclePictureColour = "e8";
    constexpr int MechLocations = 8;
    constexpr int VehicleLocations = 5;

    /// <summary>Release 12's strings: the rows' and the help lines'.</summary>
    constexpr uint32_t TonsString = 0x6e;
    constexpr uint32_t UnlimitedString = 0x385;
    constexpr uint32_t NotApplicableString = 0x6c;
    constexpr uint32_t FirstRank = 0x70;
    constexpr int32_t Ranks = 4;
    constexpr int StringBuffer = 0xfe;
    constexpr int ShortBuffer = 0x1e;
    /// <summary>A vehicle row's class words (loaded into a 15-byte buffer: 14 characters at most).</summary>
    constexpr int VehicleWordBuffer = 0xf;

    /// <summary>The jump jets' ratings by jets x 2 / 3, and the internal structure's words by its sum.</summary>
    constexpr std::array<uint32_t, 6> JumpWords = {0x56, 0x56, 0x55, 0x55, 0x50, 0x6d};
    constexpr std::array<std::pair<int32_t, uint32_t>, 4> StructureWords = {
        {{0x24, 100}, {0x38, 0x4f}, {0x51, 0x65}, {0x79, 0x51}}};
    constexpr uint32_t MostStructureWord = 0x66;
    /// <summary>A component's damage and recycle words (release 12's store's), by their figures.</summary>
    constexpr std::array<std::pair<float, uint32_t>, 5> DamageWords = {
        {{1.0f, 100}, {3.0f, 0x4f}, {5.0f, 0x65}, {7.0f, 0x51}, {9.0f, 0x66}}};
    constexpr uint32_t MostDamageWord = 0x67;
    constexpr std::array<std::pair<float, uint32_t>, 4> RecycleWords = {
        {{2.0f, 0x68}, {3.0f, 0x69}, {5.0f, 0x65}, {8.0f, 0x6a}}};
    constexpr uint32_t MostRecycleWord = 0x6b;
    constexpr uint32_t ShortWord = 0x55;
    constexpr uint32_t MediumWord = 0x50;
    constexpr uint32_t LongWord = 0x6d;
    constexpr float ShortRange = 76.0f;
    constexpr float MediumRange = 151.0f;
    constexpr int32_t TripledWeapon = 4;
    constexpr double Tripled = 3.0;

    /// <summary>The page's zones (release 12's ShowHelpFor and Click; right and bottom edges left out).</summary>
    using MCClassicParts::MCZone;

    constexpr std::array<MCZone, MCClassicInventory::Tabs> TabHover = {
        {{0xc6, 0x66, 0xcf, 0x95}, {0xc6, 0x97, 0xcf, 0xef}, {0xc6, 0xf1, 0xcf, 0x140}, {0xc6, 0x141, 0xcf, 0x17c}}};
    constexpr std::array<uint32_t, MCClassicInventory::Tabs> TabHelp = {0x29, 0x2a, 0x2b, 0x2c};
    constexpr std::array<MCZone, MCClassicInventory::Tabs> TabClick = {
        {{0xc2, 0x67, 0xd1, 0x95}, {0xc2, 0x96, 0xd1, 0xf1}, {0xc2, 0xf2, 0xd1, 0x140}, {0xc2, 0x141, 0xd1, 0x17c}}};
    constexpr MCZone InventoryHover{7, 0x6a, 0xb3, 0x178};
    constexpr MCZone StoreColumnHover{0x270, 0x10, 0x27d, 0x1dd};
    constexpr MCZone StoreHover{0xd3, 0x10, 0x270, 0x1dd};
    constexpr uint32_t InventoryHelp = 0x2d;
    constexpr uint32_t PilotsHelp = 0x2e;
    constexpr uint32_t StoreColumnHelp = 0x2f;
    constexpr uint32_t StoreHelp = 0x30;
    /// <summary>A 'Mech row's help zones (local, right and bottom left out): its A W J and its battle rating bar.</summary>
    constexpr std::array<MCZone, 3> VariantHover = {
        {{0x9a, 5, 0xab, 0x15}, {0xac, 5, 0xbd, 0x15}, {0xbe, 5, 0xd0, 0x15}}};
    constexpr std::array<uint32_t, 3> VariantHelp = {0x44, 0x45, 0x46};
    constexpr MCZone RatingHover{0xd9, 5, 0xe1, 0x6a};
    constexpr uint32_t RatingHelp = 0x37;
    /// <summary>A 'Mech row's A W J take a press strictly inside these; a vehicle row's art there isn't picked up.</summary>
    constexpr int VariantClickLeft = 0x9a;
    constexpr int VariantClickRight = 0xd0;
    constexpr int VariantClickTop = 5;
    constexpr int VariantClickBottom = 0x16;
    constexpr MCZone VehicleNoPickup{0x94, 5, 0xca, 0x16};

    /// <summary>The sounds: the A W J's click, and the pages' own.</summary>
    constexpr uint32_t ClickSound = 0xf;
    using MCClassicParts::PickedUpSound;
    using MCClassicParts::PilotPickedSpeech;
    using MCClassicParts::PilotSpeech;
    using MCClassicParts::PlacedSound;
    using MCClassicParts::RefusedSound;
    using MCClassicParts::TabSound;
    constexpr uint32_t TooPoorMessage = 0x4d;
    constexpr uint32_t ForceFullMessage = 0x374;
    constexpr uint32_t NearLimitMessage = 0x372;
    constexpr uint32_t PilotSaleSubtitle = 0x5f;

    /// <summary>The icon carried: where it's put from the mouse when picked up from the store, and as the mouse moves.</summary>
    constexpr int StorePickupFromMouse = 0x10;
    constexpr int IconFromMouse = 0xf;
    constexpr int StoreIconFromRowX = 6;
    constexpr int StoreIconFromRowY = 0x21;
    constexpr int PilotIconFromRowY = 0x25;

    /// <summary>The purchase dialog (release 12's MCPurchaseDlg, Init(0xe5, 0xa2, 0xb5, 0x9c)) and its parts.</summary>
    constexpr int DialogLeft = 0xe5;
    constexpr int DialogTop = 0xa2;
    constexpr std::string_view DialogFrame = "art:logart/lspcb00";
    constexpr int DialogFrameWidth = 178;
    constexpr int DialogFrameHeight = 153;
    constexpr std::string_view SpinUpArt = "art:logart/lspcb05";
    constexpr std::string_view SpinDownArt = "art:logart/lspcb06";
    constexpr std::string_view SpinUpHeldArt = "art:logart/lspcb07";
    constexpr std::string_view SpinDownHeldArt = "art:logart/lspcb09";
    constexpr int SpinLeft = 0x92;
    constexpr int SpinUpTop = 0x53;
    constexpr int SpinDownTop = 0x5b;
    constexpr int SpinWidth = 9;
    constexpr int SpinHeight = 7;
    constexpr std::string_view AcceptArt = "art:logart/lspcb01";
    constexpr std::string_view CancelArt = "art:logart/lspcb02";
    constexpr int AcceptLeft = 0x3f;
    constexpr int CancelLeft = 0x76;
    constexpr int ButtonsTop = 0x82;
    constexpr int ButtonWidth = 49;
    constexpr int ButtonHeight = 14;
    constexpr int DialogPictureLeft = 10;
    constexpr int DialogPictureTop = 0x1b;
    constexpr int DialogPictureSize = 30;
    constexpr std::array<std::string_view, 8> KindTitles = {
        "art:logart/lspcbm00", "art:logart/lspcbm01", "art:logart/lspcbp00", "art:logart/lspcbp01",
        "art:logart/lspcbc00", "art:logart/lspcbc01", "art:logart/lspcbv00", "art:logart/lspcbv01"};
    constexpr int KindTitleLeft = 3;
    constexpr int KindTitleTop = 3;
    constexpr int KindTitleWidth = 172;
    constexpr int KindTitleHeight = 17;
    constexpr int LabelLeft = 0x15;
    constexpr int RemainingLeft = 0x16;
    constexpr int UnitsLeft = 0x91;
    constexpr int CostTop = 0x47;
    constexpr int QuantityLabelTop = 0x57;
    constexpr int RemainingTop = 0x6c;
    constexpr int FiguresRight = 0x8e;
    constexpr int QuantityLeft = 0x7e;
    constexpr int QuantityWidth = 0x11;
    constexpr int QuantityTop = 0x55;
    constexpr int TitleLeft = 0x2a;
    constexpr int TitleTop = 0x20;
    constexpr int SubtitleTop = 0x2e;
    constexpr uint32_t CostString = 0x48;
    constexpr uint32_t QuantityString = 0x49;
    constexpr uint32_t RemainingString = 0x4a;
    constexpr uint32_t PointsString = 0x4b;
    constexpr MCZone AcceptZone{0x40, 0x83, 0x6f, 0x8f};
    constexpr MCZone CancelZone{0x77, 0x83, 0xa6, 0x8f};
    constexpr MCZone SpinUpZone{0x92, 0x53, 0x9b, 0x5a};
    constexpr MCZone SpinDownZone{0x92, 0x5b, 0x9b, 0x62};
    constexpr int32_t MostOnSpinner = 199;
    constexpr int32_t MostByRepeat = 200;
    constexpr int32_t SellPartType = 5;
    constexpr int32_t FireType = 3;

    /// <summary>The mouse's events (MCCampaignClassic's), the arrows' repeat, the columns held.</summary>
    using MCClassicParts::LeftButton;
    using MCClassicParts::MouseMove;
    using MCClassicParts::MousePress;
    using MCClassicParts::MouseRelease;
    using MCClassicParts::MouseWheel;
    using MCClassicParts::NowMs;
    using MCClassicParts::PlayPilotSpeech;
    using MCClassicParts::RepeatMs;
    using MCClassicParts::RightButton;
    constexpr int GrabbedInventory = 1;
    constexpr int GrabbedStore = 2;

    std::string GameString(uint32_t id, int buffer = StringBuffer)
    {
        return LoadGameString(id, buffer);
    }

    std::string Art(std::string_view name, int32_t index)
    {
        return std::format("art:logart/{}{:02}", name, index);
    }

    /// <summary>A unit's <c>unit:</c> outline as release 12's store drew it: every location whole, where it drew it.</summary>
    std::string WholeOutline(bool mech, int32_t nameIndex, std::string_view ending)
    {
        std::vector<std::optional<int32_t>> states(static_cast<size_t>(mech ? MechLocations : VehicleLocations), -1);
        return MCRmlArt::UnitSource(mech, nameIndex, states) + std::string(ending);
    }

    /// <summary>A store count: the "unlimited" mark below zero (a 'Mech's and a part's through its %d).</summary>
    std::string StockText(int32_t count)
    {
        return count < 0 ? MCFormatPrintf(GameString(UnlimitedString).c_str(), count) : std::to_string(count);
    }

    /// <summary>
    /// Release 12's DrawInventoryList: a store row's weapons (short, medium, long) and equipment, a line each in the
    /// green font; the line written last.
    /// </summary>
    std::optional<std::string> PaintWeapons(MCPainter& painter, const MCInventoryList& inventory)
    {
        std::array<std::vector<const MCLogInventoryItem*>, 3> ranges;

        for (const std::shared_ptr<MCLogInventoryItem>& item : inventory.Items)
        {
            const MCMasterComponent& component = MasterComponentList[item->MasterID];

            if (!IsWeapon(component.Form) && component.Form != MCComponentForm::Weapon)
            {
                continue;
            }

            const float range = component.WeaponRange[3];
            ranges[range < ShortRange ? 0 : range < MediumRange ? 1 : 2].push_back(item.get());
        }

        for (const std::shared_ptr<MCLogInventoryItem>& item : inventory.Items)
        {
            if (IsEquipment(MasterComponentList[item->MasterID].Form))
            {
                ranges[2].push_back(item.get());
            }
        }

        std::optional<std::string> last;
        int line = 0;

        for (const std::vector<const MCLogInventoryItem*>& group : ranges)
        {
            for (const MCLogInventoryItem* item : group)
            {
                last = std::format("{} {}", item->Count, std::string_view(item->Name));
                painter.Text(WeaponsLeft, (GreenFont->Height() + 1) * line + WeaponsTop, *GreenFont, *last);
                ++line;
            }
        }

        return last;
    }

    template <size_t Count>
    uint32_t WordFor(float value, const std::array<std::pair<float, uint32_t>, Count>& words, uint32_t most)
    {
        for (const auto& [under, word] : words)
        {
            if (value < under)
            {
                return word;
            }
        }

        return most;
    }
}

MCPurchaseClassic::MCPurchaseClassic(MCClassicHost& host) : _Host(host), _Inventory(host), _StoreScroll(StoreHeight)
{
}

void MCPurchaseClassic::SetUp()
{
    OnHide();
    const auto tab =
        static_cast<MCTab>(GlobalLog() != nullptr ? std::clamp(GlobalLog()->CurrentInvTab, 0,
                                                               static_cast<int32_t>(MCClassicInventory::Tabs) - 1)
                                                  : 0);
    _Inventory.SetUp(tab, true, true);
    // Release 12 made the store's rows afresh on each visit (SetUpMechPurchase): each 'Mech's picture taken again.
    _PictureIndex.clear();
    ShowStore(tab, false);
}

void MCPurchaseClassic::OnHide()
{
    if (_Carry.has_value())
    {
        _Inventory.Unlift();
        _Carry.reset();
    }

    if (_Deal.has_value())
    {
        CloseDeal(false);
    }

    // A column held is let go: its arrow drawn up again, its slider no longer following when the page comes back.
    _Grabbed = 0;
    _Inventory.Scroll().Release(false);
    _StoreScroll.Release(false);
}

void MCPurchaseClassic::ShowInventory(MCTab tab)
{
    _Inventory.SetUp(tab, true, true);
}

void MCPurchaseClassic::ShowAsOn(MCTab tab)
{
    _Carry.reset();
    _Deal.reset();
    _Inventory.ShowTab(tab, true, true);
    ListStore(tab, false);
}

void MCPurchaseClassic::ShowStore(MCTab tab, bool keepScroll)
{
    if (tab == MCTab::Mechs && GlobalLog() != nullptr)
    {
        // Each 'Mech shows the first variant still on sale (release 12's SetUpMechPurchase).
        for (const std::shared_ptr<MCPurMech>& purMech : GlobalLog()->PurMechList->Mechs)
        {
            int32_t variant = 0;

            if (purMech->Variants[0]->NumAvailable == 0)
            {
                variant = purMech->Variants[1]->NumAvailable != 0 ? 1 : purMech->Variants[2]->NumAvailable != 0 ? 2 : 0;
            }

            purMech->CurVariant = variant;
        }
    }

    ListStore(tab, keepScroll);
}

void MCPurchaseClassic::ListStore(MCTab tab, bool keepScroll)
{
    // The rows of another tab are new rows: a 'Mech's picture is taken again at its first showing.
    if (tab != _StoreTab)
    {
        _PictureIndex.clear();
    }

    _StoreTab = tab;
    const int rows = static_cast<int>(StoreRows().size());
    const int height = StorePaneHeight();
    _StoreScroll.SetPaneHeight(height);
    _StoreScroll.Show(std::max(rows * StoreRowHeight, height), keepScroll);
    _StoreScroll.SetRowHeight(rows == 0 ? 0 : StoreRowHeight);
}

std::vector<MCPurchaseClassic::MCStoreRow> MCPurchaseClassic::StoreRows() const
{
    std::vector<MCStoreRow> rows;
    const std::shared_ptr<MCLogistics> log = GlobalLog();

    if (log == nullptr)
    {
        return rows;
    }

    switch (_StoreTab)
    {
        case MCTab::Mechs:
        {
            for (const std::shared_ptr<MCPurMech>& purMech : log->PurMechList->Mechs)
            {
                rows.push_back(MCStoreRow{.Mech = purMech});
            }

            break;
        }
        case MCTab::Pilots:
        {
            for (const std::shared_ptr<MCPurPilotData>& pilot : log->PurPilotList->Pilots)
            {
                if (pilot->Status == MCPurPilotData::ForHire)
                {
                    rows.push_back(MCStoreRow{.Pilot = pilot});
                }
            }

            break;
        }
        case MCTab::Components:
        {
            for (std::shared_ptr<MCLogInventoryItem>& part : MCStore::ListedParts())
            {
                rows.push_back(MCStoreRow{.Part = std::move(part)});
            }

            break;
        }
        case MCTab::Vehicles:
        {
            for (const std::shared_ptr<MCPurVehicle>& purVehicle : log->PurVehicleList->Vehicles)
            {
                rows.push_back(MCStoreRow{.Vehicle = purVehicle});
            }

            break;
        }
    }

    return rows;
}

std::optional<MCPurchaseClassic::MCStoreRow> MCPurchaseClassic::StoreRowAt(int x, int y, bool press, int& top) const
{
    constexpr MCClassicParts::MCListPlace Place{.Left = StoreLeft,
                                                .Top = StoreTop,
                                                .ContentWidth = StoreContentWidth,
                                                .RowWidth = StoreRowWidth,
                                                .RowHeight = StoreRowHeight};
    const std::vector<MCStoreRow> rows = StoreRows();
    const std::optional<size_t> at = MCClassicParts::ListRowAt(Place, _StoreScroll, rows.size(), x, y, press, top);
    return at.has_value() ? std::optional<MCStoreRow>(rows[*at]) : std::nullopt;
}

int MCPurchaseClassic::PictureIndexOf(const MCPurMech& purMech)
{
    // The picture and the diagram keep the variant the row first showed (release 12's PictureIndex).
    const auto [at, made] = _PictureIndex.try_emplace(
        &purMech, purMech.Variants[static_cast<size_t>(std::max(purMech.CurVariant, 0))]->NameIndex);
    return at->second;
}

bool MCPurchaseClassic::ForceFull()
{
    if (NumUnits() < MaxUnits())
    {
        return false;
    }

    PlayLogSound(RefusedSound);
    _Host.ShowMessage(GameString(ForceFullMessage));
    return true;
}

void MCPurchaseClassic::WarnNearLimit()
{
    const int32_t units = NumUnits();

    if (units < UnitWarning())
    {
        return;
    }

    const int32_t most = MaxUnits();
    PlayLogSound(RefusedSound);
    _Host.ShowMessage(units == most ? GameString(ForceFullMessage)
                                    : MCFormatPrintf(GameString(NearLimitMessage).c_str(), units, most));
}

// The mouse

void MCPurchaseClassic::Mouse(int kind, int x, int y, int button)
{
    _MouseY = y;
    // Port-only: on a wide stage the store is 1998's moved right (MCCampaignClassic::PagePoint); the inventory takes the
    // width itself.
    const int extra = _Host.LeftExtra();
    const int storeX = x - extra;

    // What holds the mouse first: the dialog, a carry, a scroll column held.
    if (_Deal.has_value())
    {
        DialogMouse(kind, x, y, button);
        return;
    }

    if (_Carry.has_value())
    {
        CarryMouse(kind, x, y, button);
        return;
    }

    if (_Grabbed != 0)
    {
        MCClassicParts::MCScroll& scroll = _Grabbed == GrabbedInventory ? _Inventory.Scroll() : _StoreScroll;
        const int top = _Grabbed == GrabbedInventory ? MCClassicInventory::Top : StoreTop;
        const int right = _Grabbed == GrabbedInventory ? _Inventory.PaneRight() : StoreLeft + StoreWidth + extra;

        if (kind == MouseMove)
        {
            scroll.Drag(y - top);
        }
        else if (kind == MouseRelease)
        {
            // Release 12's column took a release from a pixel left of it.
            scroll.Release(x >= right - MCClassicParts::MCScroll::SliderWidth - 1);
            _Grabbed = 0;
        }

        return;
    }

    const bool inStore =
        storeX >= StoreLeft && storeX < StoreLeft + StoreWidth && y >= StoreTop && y < StoreTop + StorePaneHeight();

    if (kind == MouseWheel)
    {
        if (_Inventory.InPane(x, y))
        {
            _Inventory.Scroll().Wheel(button);
        }
        else if (inStore)
        {
            _StoreScroll.Wheel(button);
        }

        return;
    }

    if (_Inventory.InPane(x, y))
    {
        InventoryMouse(kind, x, y, button);
    }
    else if (inStore)
    {
        StoreMouse(kind, x, y, button);
    }
    else
    {
        ScreenHover(x, y);

        if (kind == MousePress && button == LeftButton)
        {
            ScreenClick(x, y);
        }
    }
}

void MCPurchaseClassic::ScreenHover(int x, int y)
{
    // Release 12's ShowHelpFor: INVENTORY INFORMATION blank, the bar's lights off, then the help of what's pointed at.
    _Inventory.Blank();

    if (_Host.BarHover(x, y))
    {
        return;
    }

    // On a wide stage the inventory's zone is wider, the rest 1998's moved right.
    const int extra = _Host.LeftExtra();
    const int movedX = x - extra;

    for (size_t tab = 0; tab < TabHover.size(); ++tab)
    {
        if (TabHover[tab].Holds(movedX, y))
        {
            _Host.ShowHelp(TabHelp[tab]);
            return;
        }
    }

    if (InventoryHover.Widened(extra).Holds(x, y))
    {
        _Host.ShowHelp(_Inventory.Tab() == MCTab::Pilots ? PilotsHelp : InventoryHelp);
    }
    else if (StoreColumnHover.Holds(movedX, y))
    {
        _Host.ShowHelp(StoreColumnHelp);
    }
    else if (StoreHover.Holds(movedX, y))
    {
        _Host.ShowHelp(StoreHelp);
    }
    else
    {
        _Host.ShowHelp(std::nullopt);
    }
}

void MCPurchaseClassic::ScreenClick(int x, int y)
{
    if (_Host.BarClick(x, y))
    {
        return;
    }

    for (size_t tab = 0; tab < TabClick.size(); ++tab)
    {
        if (TabClick[tab].Holds(x - _Host.LeftExtra(), y))
        {
            PlayLogSound(TabSound);
            _Inventory.SetUp(static_cast<MCTab>(tab), true, true);
            ShowStore(static_cast<MCTab>(tab), false);
        }
    }
}

void MCPurchaseClassic::InventoryMouse(int kind, int x, int y, int button)
{
    if (kind == MousePress && button == LeftButton && _Inventory.OnColumn(x))
    {
        if (_Inventory.Scroll().ContentHeight() > 0)
        {
            _Grabbed = GrabbedInventory;
            _Inventory.Scroll().Press(y - MCClassicInventory::Top);
            _RepeatAt = NowMs() + RepeatMs;
        }

        return;
    }

    const std::optional<MCClassicInventory::MCRow> row =
        _Inventory.RowAt(x, y, kind == MousePress && button == LeftButton);

    if (!row.has_value())
    {
        return;
    }

    // The row pointed at: its details, its help; a press picks it up (the left button drags, the right carries).
    _Inventory.ShowDetails(*row);

    if (kind == MouseMove)
    {
        _Host.ShowHelp(row->Warrior != nullptr ? PilotsHelp : InventoryHelp);
        return;
    }

    if (kind != MousePress || (button != LeftButton && button != RightButton))
    {
        return;
    }

    if (row->Warrior != nullptr)
    {
        PlayPilotSpeech(row->Warrior->PilotAudio, PilotPickedSpeech);
    }
    else
    {
        PlayLogSound(PickedUpSound);
    }

    const bool right = button == RightButton;
    const auto [iconX, iconY] = _Host.IconAt(IconFromMouse);
    _Carry = MCCarry{.Inventory = row, .Right = right, .IconX = iconX, .IconY = iconY};

    // Dragged, a unit leaves the list (release 12 took it into the force); a component stays.
    if (!right && row->Part == nullptr)
    {
        _Inventory.Lift(*row);
    }
}

void MCPurchaseClassic::StoreMouse(int kind, int x, int y, int button)
{
    const bool press = kind == MousePress && button == LeftButton;
    // The store's own point (1998's, moved right on a wide stage); the icon keeps the stage's.
    const int storeX = x - _Host.LeftExtra();

    if (press && storeX > StoreLeft + StoreContentWidth)
    {
        if (_StoreScroll.ContentHeight() > 0)
        {
            _Grabbed = GrabbedStore;
            _StoreScroll.Press(y - StoreTop);
            _RepeatAt = NowMs() + RepeatMs;
        }

        return;
    }

    int top = 0;
    const std::optional<MCStoreRow> row = StoreRowAt(storeX, y, press, top);

    if (!row.has_value())
    {
        return;
    }

    const int localX = storeX - StoreLeft;
    const int localY = y - top;
    uint32_t help = StoreHelp;

    if (row->Mech != nullptr)
    {
        for (size_t variant = 0; variant < VariantHover.size(); ++variant)
        {
            if (VariantHover[variant].Holds(localX, localY))
            {
                help = VariantHelp[variant];
            }
        }

        if (help == StoreHelp && RatingHover.Holds(localX, localY))
        {
            help = RatingHelp;
        }
    }

    _Host.ShowHelp(help);

    if (kind != MousePress || (button != LeftButton && button != RightButton))
    {
        return;
    }

    const bool right = button == RightButton;
    bool inStock = false;

    if (row->Mech != nullptr)
    {
        if (ForceFull())
        {
            return;
        }

        MCPurMech& purMech = *row->Mech;

        if (localX > VariantClickLeft && localX < VariantClickRight && localY > VariantClickTop &&
            localY < VariantClickBottom)
        {
            purMech.CurVariant = localX < VariantButtons[1].X ? 0 : localX < VariantButtons[2].X ? 1 : 2;
            PlayLogSound(ClickSound);
            return;
        }

        inStock = purMech.Variants[static_cast<size_t>(purMech.CurVariant)]->NumAvailable != 0;
    }
    else if (row->Vehicle != nullptr)
    {
        if (ForceFull())
        {
            return;
        }

        inStock = !VehicleNoPickup.Holds(localX, localY) && row->Vehicle->Data->NumAvailable != 0;
    }
    else if (row->Part != nullptr)
    {
        inStock = row->Part->Count != 0;
    }
    else
    {
        inStock = true;
    }

    if (!inStock)
    {
        PlayLogSound(RefusedSound);
        return;
    }

    if (row->Pilot != nullptr)
    {
        PlayPilotSpeech(row->Pilot->PilotAudio, PilotPickedSpeech);
    }
    else
    {
        PlayLogSound(PickedUpSound);
    }

    // The icon follows the mouse on the stage (unscaled over a wide stage's larger store).
    const auto [iconX, iconY] = _Host.IconAt(StorePickupFromMouse);
    _Carry = MCCarry{.Store = row, .Right = right, .IconX = iconX, .IconY = iconY};
}

void MCPurchaseClassic::CarryMouse(int kind, int x, int y, int button)
{
    if (kind == MouseMove)
    {
        if (!_Carry->Right)
        {
            std::tie(_Carry->IconX, _Carry->IconY) = _Host.IconAt(IconFromMouse);
        }

        return;
    }

    // The button that picked it up puts it down.
    if (kind != MouseRelease || button != (_Carry->Right ? RightButton : LeftButton))
    {
        return;
    }

    const MCCarry carry = *_Carry;
    _Carry.reset();
    _Inventory.Unlift();

    if (carry.Store.has_value())
    {
        DropFromStore(carry, x, y);
    }
    else
    {
        DropFromInventory(carry, x, y);
    }
}

bool MCPurchaseClassic::OverStore(int x, int y) const
{
    const int storeX = x - _Host.LeftExtra();
    return StoreLeft < storeX && storeX < StoreLeft + StoreContentWidth && StoreTop < y &&
           y < StoreTop + StorePaneHeight();
}

bool MCPurchaseClassic::HoldsPane() const
{
    return _Grabbed == GrabbedStore;
}

int MCPurchaseClassic::StorePaneHeight() const
{
    return StoreHeight - _Host.PaneCut();
}

void MCPurchaseClassic::DropFromStore(const MCCarry& carry, int x, int y)
{
    // Dropped back on the store, or anywhere but the inventory, nothing happens; a carry's put-down buys anywhere.
    const bool overStore = OverStore(x, y);

    if (!carry.Right && !_Inventory.OverInside(x, y))
    {
        PlayLogSound(overStore ? PlacedSound : RefusedSound);
        return;
    }

    const MCStoreRow& row = *carry.Store;

    if (row.Mech != nullptr)
    {
        MCPurMech& purMech = *row.Mech;
        const MCPurMechData& data = *purMech.Variants[static_cast<size_t>(purMech.CurVariant)];

        if (ResourcePoints < data.Cost)
        {
            PlayLogSound(RefusedSound);
            _Host.ShowMessage(GameString(TooPoorMessage));
            return;
        }

        PlayLogSound(PlacedSound);
        const int32_t picture = PictureIndexOf(purMech);
        Open(MCDeal{.Type = 0,
                    .UnitCost = data.Cost,
                    .Most = MaxPurchase(data.NumAvailable),
                    .Title = data.Name,
                    .Subtitle = std::format("{:.0f} Ton {} 'Mech", data.CurTonnage,
                                            GameString(WeightClassString(data.CurTonnage))),
                    .Picture = [picture](MCPainter& painter)
                    { PaintStoreDiagram(painter, 0, 0, picture, MCRmlArt::AsReleasedPixels); },
                    .Answer =
                        [this, weak = std::weak_ptr<MCPurMech>(row.Mech)](bool accepted, int32_t quantity)
                    {
                        const std::shared_ptr<MCPurMech> bought = weak.lock();

                        if (!accepted || quantity == 0 || bought == nullptr)
                        {
                            return;
                        }

                        MCStore::BuyMechs(*bought, quantity, _Deal->UnitCost);
                        GlobalLog()->NumberMechs();
                        _Inventory.SetUp(MCTab::Mechs, true, true);
                        WarnNearLimit();
                    }});
        return;
    }

    if (row.Pilot != nullptr)
    {
        MCPurPilotData& pilot = *row.Pilot;

        if (ResourcePoints < pilot.Cost)
        {
            PlayLogSound(RefusedSound);
            _Host.ShowMessage(GameString(TooPoorMessage));
            return;
        }

        Open(MCDeal{.Type = 2,
                    .UnitCost = pilot.Cost,
                    .Most = 1,
                    .Title = pilot.Callsign,
                    .Picture = [index = pilot.NameIndex](MCPainter& painter)
                    { painter.Picture(0, 0, DialogPictureSize, DialogPictureSize, Art("pilot", index)); },
                    .Answer =
                        [this, weak = std::weak_ptr<MCPurPilotData>(row.Pilot)](bool accepted, int32_t)
                    {
                        const std::shared_ptr<MCPurPilotData> hired = weak.lock();

                        if (!accepted || hired == nullptr)
                        {
                            return;
                        }

                        MCStore::HirePilot(*hired, _Deal->UnitCost);
                        GlobalLog()->NumberPilots();
                        _Inventory.SetUp(MCTab::Pilots, true, true);
                        // The store's pilots listed again in a picture 3 pixels narrower, where they were scrolled to.
                        _PilotsNarrowed = true;
                        ShowStore(MCTab::Pilots, true);
                        PlayPilotSpeech(hired->PilotAudio, PilotSpeech);
                    }});
        return;
    }

    if (row.Part != nullptr)
    {
        const MCMasterComponent& component = MasterComponentList[row.Part->MasterID];

        if (component.ResourcePoints > ResourcePoints)
        {
            _Host.ShowMessage(GameString(TooPoorMessage));
            PlayLogSound(RefusedSound);
            return;
        }

        PlayLogSound(PlacedSound);
        Open(MCDeal{.Type = 4,
                    .UnitCost = component.ResourcePoints,
                    .Most = row.Part->Count,
                    .Title = component.Name,
                    .Picture = [index = row.Part->RangeIndex](MCPainter& painter)
                    { painter.Picture(0, 0, DialogPictureSize, DialogPictureSize, Art("lscicc", index)); },
                    .Answer =
                        [this, weak = std::weak_ptr<MCLogInventoryItem>(row.Part)](bool accepted, int32_t quantity)
                    {
                        const std::shared_ptr<MCLogInventoryItem> bought = weak.lock();

                        if (!accepted || quantity == 0 || bought == nullptr)
                        {
                            return;
                        }

                        std::shared_ptr<MCLogInventoryItem> spare;

                        if (MCStore::BuyParts(*bought, quantity, _Deal->UnitCost, spare) == MCStore::MCPartRow::Listed)
                        {
                            GlobalLog()->ReIndexInventory();
                        }

                        _Inventory.SetUp(MCTab::Components, true, true);
                    }});
        return;
    }

    if (row.Vehicle != nullptr)
    {
        const MCPurVehicleData& data = *row.Vehicle->Data;

        if (ResourcePoints < data.Cost)
        {
            PlayLogSound(RefusedSound);
            _Host.ShowMessage(GameString(TooPoorMessage));
            return;
        }

        PlayLogSound(PlacedSound);
        Open(MCDeal{.Type = 6,
                    .UnitCost = data.Cost,
                    .Most = MaxPurchase(data.NumAvailable),
                    .Title = data.Name,
                    .Picture =
                        [index = data.NameIndex](MCPainter& painter)
                    {
                        painter.Fill(0, 0, SquareSize, SquareSize, Black);
                        painter.Picture(MechOutlineLeft + 1, 0, OutlineWidth, OutlineHeight,
                                        WholeOutline(false, index, MCRmlArt::AsReleasedPixels));
                    },
                    .Answer =
                        [this, weak = std::weak_ptr<MCPurVehicle>(row.Vehicle)](bool accepted, int32_t quantity)
                    {
                        const std::shared_ptr<MCPurVehicle> bought = weak.lock();

                        if (!accepted || quantity == 0 || bought == nullptr)
                        {
                            return;
                        }

                        MCStore::BuyVehicles(*bought, quantity, _Deal->UnitCost);
                        GlobalLog()->NumberVehicles();
                        _Inventory.SetUp(MCTab::Vehicles, true, true);
                        WarnNearLimit();
                    }});
    }
}

void MCPurchaseClassic::DropFromInventory(const MCCarry& carry, int x, int y)
{
    // Dropped on the store, or put down after a carry: offered for sale; else back in the list.
    if (carry.Right || OverStore(x, y))
    {
        PlayLogSound(PlacedSound);
        OfferSale(*carry.Inventory);
        return;
    }

    PlayLogSound(_Inventory.OverInside(x, y) ? PlacedSound : RefusedSound);
    _Inventory.SetUp(_Inventory.Tab(), false, true);
}

void MCPurchaseClassic::OfferSale(const MCClassicInventory::MCRow& row)
{
    // What answers the offer: the list again from where it was, its box blank.
    const auto relist = [this] { _Inventory.SetUp(_Inventory.Tab(), false, true); };

    if (row.Mech != nullptr)
    {
        if (row.Mech->Required)
        {
            relist();
            return;
        }

        const int32_t price = MCStore::SalePrice(*row.Mech);
        const MCLogMech& mech = *row.Mech;
        std::vector<std::optional<int32_t>> states;

        for (int32_t location = 0; location < MechLocations; ++location)
        {
            states.emplace_back(MCLogistics::MechBodyLocState(mech, location));
        }

        const int bar = static_cast<int32_t>(static_cast<double>(mech.BattleRating) / MostRating * 26.0);
        _Inventory.Lift(row);
        Open(MCDeal{
            .Type = 1,
            .UnitCost = -price,
            .Most = 1,
            .Title = mech.FileName,
            .Subtitle =
                std::format("{:.0f} Ton {} 'Mech", mech.CurTonnage, GameString(WeightClassString(mech.CurTonnage))),
            .Picture =
                [outline = MCRmlArt::UnitSource(true, mech.NameIndex, states) + std::string(MCRmlArt::AsReleasedPixels),
                 bar](MCPainter& painter)
            {
                constexpr int left = 2;
                constexpr int bottom = 0x1b;
                painter.Fill(0, 0, SquareSize - left, SquareSize, Black);
                painter.Picture(left + 2, 0, OutlineWidth, OutlineHeight, outline);
                painter.Line(left, bottom, left, bottom - bar, BarMid);
                painter.Line(left + 1, bottom, left + 1, bottom - bar, BarMid);
            },
            .Answer =
                [this, relist, weak = std::weak_ptr<MCLogMech>(row.Mech), price](bool accepted, int32_t)
            {
                _Inventory.Unlift();

                if (const std::shared_ptr<MCLogMech> sold = weak.lock(); accepted && sold != nullptr)
                {
                    MCStore::SellMech(*sold, price);
                    GlobalLog()->ReIndexInventory();
                    GlobalLog()->NumberMechs();
                }

                relist();
            }});
        return;
    }

    if (row.Warrior != nullptr)
    {
        const int32_t price = MCStore::SalePrice(*row.Warrior);
        _Inventory.Lift(row);
        Open(MCDeal{.Type = FireType,
                    .UnitCost = -price,
                    .Most = 1,
                    .Title = row.Warrior->Callsign,
                    .Subtitle = GameString(PilotSaleSubtitle),
                    .Picture = [portrait = MCClassicParts::PortraitSource(row.Warrior->Picture)](MCPainter& painter)
                    { painter.Picture(0, 0, DialogPictureSize, DialogPictureSize, portrait); },
                    .Answer =
                        [this, relist, weak = std::weak_ptr<MCLogWarrior>(row.Warrior), price](bool accepted, int32_t)
                    {
                        _Inventory.Unlift();

                        if (const std::shared_ptr<MCLogWarrior> sold = weak.lock(); accepted && sold != nullptr)
                        {
                            PlayPilotSpeech(sold->PilotAudio, PilotSpeech);
                            MCMechBay::Assign(*sold);
                            MCStore::FirePilot(*sold, price);
                            GlobalLog()->NumberPilots();
                        }

                        relist();
                    }});
        return;
    }

    if (row.Part != nullptr)
    {
        const int32_t price = MCStore::SalePrice(*row.Part);
        Open(MCDeal{.Type = SellPartType,
                    .UnitCost = -price,
                    .Most = row.Part->Count,
                    .Title = MasterComponentList[row.Part->MasterID].Name,
                    .Picture = [index = row.Part->RangeIndex](MCPainter& painter)
                    { painter.Picture(0, 0, DialogPictureSize, DialogPictureSize, Art("lscicc", index)); },
                    .Answer =
                        [this, relist, weak = std::weak_ptr<MCLogInventoryItem>(row.Part), price](bool accepted,
                                                                                                  int32_t quantity)
                    {
                        if (const std::shared_ptr<MCLogInventoryItem> sold = weak.lock();
                            accepted && quantity != 0 && sold != nullptr && MCStore::SellParts(*sold, quantity, price))
                        {
                            GlobalLog()->ReIndexInventory();
                        }

                        relist();
                    }});
        return;
    }

    if (row.Vehicle != nullptr)
    {
        const int32_t price = MCStore::SalePrice(*row.Vehicle);
        std::vector<std::optional<int32_t>> states;

        for (int32_t location = 0; location < VehicleLocations; ++location)
        {
            states.push_back(MCLogistics::VehicleBodyLocState(*row.Vehicle, location));
        }

        _Inventory.Lift(row);
        Open(MCDeal{.Type = 7,
                    .UnitCost = -price,
                    .Most = 1,
                    .Title = row.Vehicle->FileName,
                    .Picture =
                        [outline = MCRmlArt::UnitSource(false, row.Vehicle->NameIndex, states) +
                                   std::string(MCRmlArt::AsReleasedPixels)](MCPainter& painter)
                    {
                        painter.Fill(0, 0, SquareSize, SquareSize, Black);
                        painter.Picture(0, 0, OutlineWidth, OutlineHeight, outline);
                    },
                    .Answer =
                        [this, relist, weak = std::weak_ptr<MCLogVehicle>(row.Vehicle), price](bool accepted, int32_t)
                    {
                        _Inventory.Unlift();

                        if (const std::shared_ptr<MCLogVehicle> sold = weak.lock(); accepted && sold != nullptr)
                        {
                            MCStore::SellVehicle(*sold, price);
                            GlobalLog()->NumberVehicles();
                        }

                        relist();
                    }});
    }
}

// The purchase dialog

void MCPurchaseClassic::Open(MCDeal deal)
{
    if (deal.Most < 0)
    {
        deal.Most = MostOnSpinner;
    }

    _Deal = std::move(deal);
}

void MCPurchaseClassic::CloseDeal(bool accepted)
{
    // The answer runs with the dialog still known (its cost and count), then it goes.
    const MCDeal deal = *_Deal;

    if (deal.Answer)
    {
        deal.Answer(accepted, deal.Quantity);
    }

    _Deal.reset();
}

bool MCPurchaseClassic::Key(bool accept)
{
    if (!_Deal.has_value())
    {
        return false;
    }

    CloseDeal(accept);
    return true;
}

void MCPurchaseClassic::DialogMouse(int kind, int x, int y, int button)
{
    MCDeal& deal = *_Deal;

    if (kind == MouseRelease && button == LeftButton)
    {
        deal.Held = 0;
        return;
    }

    if (kind != MousePress || button != LeftButton)
    {
        return;
    }

    // Centred on a wide stage.
    const int localX = x - DialogLeft - _Host.Extra() / 2;
    const int localY = y - DialogTop;
    // The arrows work for purchases (even types) and a component's sale.
    const bool arrowsLocked = (deal.Type & 1) != 0 && deal.Type != SellPartType;
    const auto canAddOne = [&deal]
    { return deal.Quantity < deal.Most && deal.UnitCost * (deal.Quantity + 1) <= ResourcePoints; };

    if (AcceptZone.Holds(localX, localY) || CancelZone.Holds(localX, localY))
    {
        PlayLogSound(ClickSound);
        CloseDeal(AcceptZone.Holds(localX, localY));
        return;
    }

    if (deal.Most == 1 || arrowsLocked)
    {
        return;
    }

    if (SpinUpZone.Holds(localX, localY))
    {
        deal.Held = 1;
        deal.RepeatAt = NowMs() + RepeatMs;
        PlayLogSound(canAddOne() ? ClickSound : RefusedSound);
        deal.Quantity += canAddOne() ? 1 : 0;
    }
    else if (SpinDownZone.Holds(localX, localY))
    {
        deal.Held = -1;
        deal.RepeatAt = NowMs() + RepeatMs;
        PlayLogSound(deal.Quantity != 0 ? ClickSound : RefusedSound);
        deal.Quantity -= deal.Quantity != 0 ? 1 : 0;
    }
}

void MCPurchaseClassic::Frame()
{
    const uint64_t now = NowMs();

    if (_Deal.has_value() && _Deal->Held != 0 && now >= _Deal->RepeatAt)
    {
        MCDeal& deal = *_Deal;
        deal.RepeatAt = now + RepeatMs;

        if (deal.Held < 0)
        {
            deal.Quantity -= deal.Quantity != 0 ? 1 : 0;
        }
        else if (deal.Quantity < deal.Most && deal.UnitCost * (deal.Quantity + 1) <= ResourcePoints &&
                 deal.Quantity < MostByRepeat)
        {
            ++deal.Quantity;
        }
    }

    if (_Grabbed != 0 && now >= _RepeatAt)
    {
        _RepeatAt = now + RepeatMs;
        MCClassicParts::MCScroll& scroll = _Grabbed == GrabbedInventory ? _Inventory.Scroll() : _StoreScroll;

        if (scroll.HeldArrow() != 0)
        {
            scroll.Repeat(_MouseY - (_Grabbed == GrabbedInventory ? MCClassicInventory::Top : StoreTop));
        }
    }
}

// Painting

void MCPurchaseClassic::PaintLook(MCPainter& painter) const
{
    _Inventory.PaintPicture(painter, Background);
    _Inventory.PaintInfo(painter);
}

void MCPurchaseClassic::PaintPaneLook(MCPainter& pane)
{
    MCClassicInventory::PaintPanePicture(pane, Background);
}

void MCPurchaseClassic::PaintStoreDiagram(MCPainter& painter, int x, int y, int32_t nameIndex, std::string_view ending)
{
    MCPainter box = painter.Clipped(x, y, SquareSize, SquareSize);
    box.Fill(x, y, SquareSize, SquareSize, Black);
    box.Picture(x + MechOutlineLeft, y, OutlineWidth, OutlineHeight, WholeOutline(true, nameIndex, ending));
}

void MCPurchaseClassic::PaintMechRow(MCPainter& painter, MCPurMech& purMech, std::optional<size_t> variant)
{
    const size_t shownVariant = variant.value_or(static_cast<size_t>(std::max(purMech.CurVariant, 0)));
    MCPurMechData& data = *purMech.Variants[shownVariant];
    const int32_t picture = PictureIndexOf(purMech);
    MCPainter row = painter.Clipped(0, 0, RowArtWidth, StoreRowHeight);
    row.Picture(0, 0, RowArtWidth, StoreRowHeight, RowArt[0]);
    row.Picture(NameArtLeft, NameArtTop, MechNameWidth, NameArtHeight, Art("lspflma", data.NameIndex));
    row.Picture(ScaleLeft, ScaleTop, ScaleWidth, ScaleHeight, Art("lscdsm", data.NameIndex));
    MCPainter pictureBox = row.Clipped(PictureLeft, PictureTop, PictureWidth, PictureHeight);
    pictureBox.Fill(PictureLeft, PictureTop, PictureWidth, PictureHeight, Black);
    pictureBox.Picture(PictureLeft, PictureTop, PictureWidth, PictureHeight,
                       std::format("{}{}/{}", MCRmlArt::ClassicDiagramScheme, picture, WholeShades));

    // The texts: weight, class, armour, structure, speed.
    int32_t internals = 0;

    for (const uint8_t points : data.CurInternalStructure)
    {
        internals += points;
    }

    uint32_t structureWord = MostStructureWord;

    for (const auto& [under, word] : StructureWords)
    {
        if (internals < under)
        {
            structureWord = word;
            break;
        }
    }

    const auto write = [&row](int x, int y, std::string_view text) { row.Text(x, y, *YellowDropFont, text); };
    write(MechTextLeft, MechTextRows[0],
          std::format("{:.0f} {}", data.CurTonnage, GameString(TonsString, ShortBuffer)));
    write(MechTextLeft, MechTextRows[1], GameString(WeightClassString(data.CurTonnage)));
    write(TextRight, MechTextRows[0], GameString(ArmorClassString(data.ArmorTonnage)));
    write(TextRight, MechTextRows[1], GameString(structureWord));
    std::string jump = std::format("{} m/s", data.MaxRunSpeed);
    write(MechTextLeft, MechTextRows[2], jump);

    // The weapons, and the jump jets' rating (beyond the table's, the line written last).
    int32_t jumpJets = 0;

    for (const std::shared_ptr<MCLogInventoryItem>& item : data.Inventory->Items)
    {
        if (MasterComponentList[item->MasterID].Form == MCComponentForm::JumpJet)
        {
            jumpJets = item->Count;
        }
    }

    if (std::optional<std::string> last = PaintWeapons(row, *data.Inventory); last.has_value())
    {
        jump = *last;
    }

    if (jumpJets == 0)
    {
        jump = GameString(NotApplicableString);
    }
    else if (const auto rating = static_cast<size_t>(jumpJets * 2 / 3); rating < JumpWords.size())
    {
        jump = GameString(JumpWords[rating]);
    }

    write(TextRight, MechTextRows[2], jump);

    // The battle rating bar.
    const auto bar = static_cast<int32_t>(static_cast<double>(data.BattleRating) / MostRating * RatingPixels);
    const int barTop = BarBottom - bar;
    const int topLine = BarBottom - 1 - bar;
    row.Line(BarLeft + 1, BarBottom, BarRight - 1, BarBottom, BarDark);
    row.Line(BarLeft, topLine, BarRight, topLine, BarLight);
    row.Line(BarLeft, BarBottom - 1, BarLeft, barTop, BarLight);
    row.Line(BarRight, BarBottom - 1, BarRight, barTop, BarDark);

    for (int x = BarLeft + 1; x < BarRight; ++x)
    {
        row.Line(x, BarBottom - 1, x, barTop, BarMid);
    }

    row.Line(BarLeft + 1, BarBottom - 2 - bar, BarRight - 1, BarBottom - 2 - bar, Black);
    row.Pixel(BarRight - 1, BarBottom - 1, BarDark);
    row.Pixel(BarLeft + 1, barTop, BarLight);
    row.Pixel(BarLeft, topLine, Black);
    row.Pixel(BarRight, topLine, Black);

    // The variant buttons (drawn A, J, W), the shown variant's name art over the row's.
    for (const size_t variant : VariantDrawOrder)
    {
        const MCVariantButton& button = VariantButtons[variant];
        int art = button.InStock;

        if (variant == shownVariant)
        {
            painter.Picture(NameArtLeft, NameArtTop, MechNameWidth, NameArtHeight,
                            Art(VariantNameArt[variant], purMech.Variants[variant]->NameIndex));
            art = button.Shown;
        }
        else if (purMech.Variants[variant]->NumAvailable == 0)
        {
            art = button.SoldOut;
        }

        painter.Picture(button.X, VariantTop, VariantSize, VariantHeight, Art("lspbim", art));
    }

    if (data.NumAvailable != 0)
    {
        PaintStoreDiagram(painter, SquareLeft, SquareTop, picture, MCRmlArt::AsReleased);
    }
    else
    {
        // Sold out: its name art, the diagram and picture wiped, the sold-out outline (not cut to the picture's box).
        painter.Picture(NameArtLeft, NameArtTop, MechNameWidth, NameArtHeight,
                        Art(SoldOutNameArt[shownVariant], data.NameIndex));
        painter.Fill(SquareLeft, SquareTop, SquareSize, SquareSize, Black);
        painter.Fill(PictureLeft, SoldOutWipeTop, PictureWidth, PictureHeight, Black);
        painter.Picture(
            PictureLeft, PictureTop, PictureWidth, PictureHeight,
            std::format("{}mechrep{:02}/{}/all", MCRmlArt::ClassicShapesScheme, data.NameIndex, SoldOutFrame));
    }

    painter.Text(MechStockLeft, StockTop, *YellowDropFont, StockText(data.NumAvailable));
    painter.Text(CostLeft, StockTop, *YellowDropFont, std::to_string(data.Cost));
    MCClassicParts::PaintDescription(painter, data.Description, DescriptionLeft, DescriptionTop, DescriptionWidth,
                                     DescriptionHeight);
}

void MCPurchaseClassic::PaintPilotRow(MCPainter& painter, const MCPurPilotData& pilot)
{
    // A hired pilot (health cleared) isn't drawn.
    if (pilot.Health == 0)
    {
        return;
    }

    MCPainter row = painter.Clipped(0, 0, RowArtWidth, StoreRowHeight);
    row.Picture(0, 0, RowArtWidth, StoreRowHeight, RowArt[1]);
    row.Picture(NameArtLeft, NameArtTop, NameArtWidth, NameArtHeight, Art("lspflp", pilot.NameIndex));
    row.Picture(SquareLeft, PilotPortraitTop, SquareSize, SquareSize, Art("pilot", pilot.NameIndex));
    const std::string cost = std::to_string(pilot.Cost);
    row.Text(PilotCostLeft, StockTop, *YellowDropFont, cost);
    // An out-of-range rank shows the price again.
    row.Text(RankLeft, RankTop, *YellowDropFont,
             pilot.Rank >= 0 && pilot.Rank < Ranks ? GameString(FirstRank + static_cast<uint32_t>(pilot.Rank)) : cost);
    const std::array<char, 4> skills = {pilot.Gunnery, pilot.Piloting, pilot.Jumping, pilot.Sensors};

    for (size_t skill = 0; skill < skills.size(); ++skill)
    {
        MCClassicParts::PaintSkillBar(row, skills[skill], SkillLeft, SkillTops[skill], SkillWidth);
    }

    MCClassicParts::PaintPips(row, PipLeft, PipTop, pilot.Health);
    MCClassicParts::PaintDescription(row, pilot.Description, PilotDescriptionLeft, PilotDescriptionTop,
                                     DescriptionWidth, DescriptionHeight);
}

void MCPurchaseClassic::PaintPartRow(MCPainter& painter, const MCLogInventoryItem& part)
{
    const MCMasterComponent& component = MasterComponentList[part.MasterID];
    MCPainter row = painter.Clipped(0, 0, RowArtWidth, StoreRowHeight);
    row.Picture(0, 0, RowArtWidth, StoreRowHeight, RowArt[2]);
    row.Text(PartStockLeft, StockTop, *YellowDropFont, StockText(part.Count));
    row.Text(CostLeft, StockTop, *YellowDropFont, std::to_string(component.ResourcePoints));

    if (part.Count == 0)
    {
        row.Fill(SquareLeft, SquareTop, SquareSize, SquareSize, Black);
        row.Picture(PictureLeft, PictureTop, PartPictureWidth, PictureHeight, Art("lspidc", part.RangeIndex));
        row.Picture(NameArtLeft, NameArtTop, NameArtWidth, NameArtHeight, Art("lspfdc", part.RangeIndex));
    }
    else
    {
        row.Picture(SquareLeft, SquareTop, SquareSize, SquareSize, Art("lscicc", part.RangeIndex));
        row.Picture(PictureLeft, PictureTop, PartPictureWidth, PictureHeight, Art("lspilc", part.RangeIndex));
        row.Picture(NameArtLeft, NameArtTop, NameArtWidth, NameArtHeight, Art("lspflc", part.RangeIndex));
    }

    // The store's texts, with their rating words (release 12's MCCompPurchaseBlock::Init).
    std::string range;
    std::string damage;
    std::string recycle;

    if (IsWeapon(component.Form))
    {
        const float longRange = component.WeaponRange[3];
        range = GameString(longRange < ShortRange ? ShortWord : longRange < MediumRange ? MediumWord : LongWord);
        float hit = component.Damage;

        if (component.WeaponFlags == TripledWeapon)
        {
            hit = static_cast<float>(hit * Tripled);
        }

        damage = std::format("{:.2f} ({})", hit, GameString(WordFor(hit, DamageWords, MostDamageWord)));
        recycle = std::format("{:.2f} s ({})", component.RecycleTime,
                              GameString(WordFor(component.RecycleTime, RecycleWords, MostRecycleWord)));
    }
    else
    {
        const MCStore::MCComponentTexts texts = MCStore::ComponentTexts(part.MasterID);
        range = texts.Range;
        damage = texts.Damage;
        recycle = texts.Recycle;
    }

    row.Text(CostLeft, MechTextRows[2], *YellowDropFont, range);
    row.Text(CostLeft, MechTextRows[1], *YellowDropFont, damage);
    row.Text(CostLeft, MechTextRows[0], *YellowDropFont, recycle);
    MCClassicParts::PaintDescription(row, part.Description, DescriptionLeft, DescriptionTop, DescriptionWidth,
                                     DescriptionHeight);
}

void MCPurchaseClassic::PaintVehicleRow(MCPainter& painter, const MCPurVehicle& purVehicle)
{
    const MCPurVehicleData& data = *purVehicle.Data;
    MCPainter row = painter.Clipped(0, 0, RowArtWidth, StoreRowHeight);
    row.Picture(0, 0, RowArtWidth, StoreRowHeight, RowArt[3]);
    const auto write = [&row](int x, int y, std::string_view text) { row.Text(x, y, *YellowDropFont, text); };
    write(CostLeft, VehicleTextRows[0], std::format("{:.0f} {}", data.CurTonnage, GameString(TonsString)));
    write(CostLeft, VehicleTextRows[1], GameString(WeightClassString(data.CurTonnage), VehicleWordBuffer));
    write(TextRight, VehicleTextRows[0], GameString(ArmorClassString(data.ArmorTonnage), VehicleWordBuffer));
    write(CostLeft, VehicleTextRows[2], std::format("{} m/s", data.MaxMoveSpeed));
    PaintWeapons(row, *data.Inventory);
    std::string stock;
    const std::string repair = std::format("{}vr1{:02}", MCRmlArt::ClassicShapesScheme, data.NameIndex);

    if (data.NumAvailable == 0)
    {
        row.Picture(NameArtLeft, NameArtTop, NameArtWidth, NameArtHeight, Art("lspfdv", data.NameIndex));
        row.Fill(PictureLeft, PictureTop, PictureWidth, PictureHeight, Black);
        row.Picture(PictureLeft, PictureTop, PictureWidth, PictureHeight,
                    std::format("{}/{}/all", repair, VehicleSoldOutFrame));
        stock = "0";
    }
    else
    {
        row.Picture(NameArtLeft, NameArtTop, NameArtWidth, NameArtHeight, Art("lspflv", data.NameIndex));
        MCPainter pictureBox = row.Clipped(PictureLeft, PictureTop, PictureWidth, PictureHeight);
        pictureBox.Fill(PictureLeft, PictureTop, PictureWidth, PictureHeight, Black);
        pictureBox.Picture(PictureLeft, PictureTop, PictureWidth, PictureHeight,
                           std::format("{}/{}/{}", repair, VehiclePictureFrames, VehiclePictureColour));
        row.Picture(VehicleOutlineLeft, SquareTop, OutlineWidth, OutlineHeight,
                    WholeOutline(false, data.NameIndex, MCRmlArt::AsReleased));
        // Below one, the "unlimited" mark as it stands (release 12 loaded it without its count).
        stock = data.NumAvailable < 1 ? GameString(UnlimitedString) : std::to_string(data.NumAvailable);
    }

    write(VehicleStockLeft, StockTop, stock);
    write(CostLeft, StockTop, std::to_string(data.Cost));
    MCClassicParts::PaintDescription(row, data.Description, DescriptionLeft, VehicleDescriptionTop, DescriptionWidth,
                                     VehicleDescriptionHeight);
}

void MCPurchaseClassic::PaintStoreRow(MCPainter& painter, const MCStoreRow& row)
{
    if (row.Mech != nullptr)
    {
        PaintMechRow(painter, *row.Mech);
    }
    else if (row.Pilot != nullptr)
    {
        PaintPilotRow(painter, *row.Pilot);
    }
    else if (row.Part != nullptr)
    {
        PaintPartRow(painter, *row.Part);
    }
    else if (row.Vehicle != nullptr)
    {
        PaintVehicleRow(painter, *row.Vehicle);
    }
}

void MCPurchaseClassic::PaintPane(MCPainter& painter, int emblemShift)
{
    // As tall as a wide stage leaves it: fewer rows shown, scrolled further.
    const int height = StorePaneHeight();
    _StoreScroll.SetPaneHeight(height);
    const std::vector<MCStoreRow> rows = StoreRows();
    _StoreScroll.SetRowHeight(rows.empty() ? 0 : StoreRowHeight);

    if (const int content = std::max(static_cast<int>(rows.size()) * StoreRowHeight, height);
        content != _StoreScroll.ContentHeight())
    {
        _StoreScroll.Show(content, true);
    }

    // The emblem under the list (the pilots' list alone lets it show), then the rows in the content's view.
    const bool pilots = _StoreTab == MCTab::Pilots;
    const int contentWidth = pilots && _PilotsNarrowed ? NarrowedWidth : StoreContentWidth;
    MCPainter pane = painter.Clipped(StoreLeft, StoreTop, StoreWidth, height);
    pane.Picture(StoreLeft + emblemShift, StoreTop, StoreBackgroundWidth, StoreBackgroundHeight, StoreBackground);
    MCPainter view =
        pane.Clipped(StoreLeft, StoreTop, contentWidth, height).At(StoreLeft, StoreTop - _StoreScroll.Offset());

    if (!pilots)
    {
        view.Fill(0, _StoreScroll.Offset(), contentWidth, height, Black);
    }

    for (size_t at = 0; at < rows.size(); ++at)
    {
        const int top = static_cast<int>(at) * StoreRowHeight;

        if (top + StoreRowHeight > _StoreScroll.Offset() && top < _StoreScroll.Offset() + height)
        {
            MCPainter row = view.At(0, top);
            PaintStoreRow(row, rows[at]);
        }
    }

    MCClassicParts::PaintColumn(painter, StoreLeft + StoreContentWidth, StoreTop, height, _StoreScroll);
}

void MCPurchaseClassic::PaintAll(MCPainter& painter) const
{
    PaintLook(painter);
    PaintPaneLook(painter);
    _Inventory.PaintAll(painter);
    // A copy, its store's tab and dialog changed as the player's presses would change them.
    MCPurchaseClassic scratch = *this;
    scratch._Carry.reset();

    for (size_t tab = 0; tab < MCClassicInventory::Tabs; ++tab)
    {
        scratch._StoreTab = static_cast<MCTab>(tab);
        scratch.PaintPane(painter);

        for (const MCStoreRow& row : scratch.StoreRows())
        {
            if (row.Mech == nullptr)
            {
                scratch.PaintStoreRow(painter, row);
                continue;
            }

            // Each variant shown, its picture taken from it (as a row first showing it would).
            for (size_t variant = 0; variant < row.Mech->Variants.size(); ++variant)
            {
                scratch._PictureIndex[row.Mech.get()] = row.Mech->Variants[variant]->NameIndex;
                scratch.PaintMechRow(painter, *row.Mech, variant);
            }
        }
    }

    // Each kind's dialog with the spinner, its arrows up and each held.
    constexpr int32_t Spun = 2;
    constexpr std::array<int, 3> HeldArrows = {0, 1, -1};

    for (size_t type = 0; type < KindTitles.size(); ++type)
    {
        for (const int held : HeldArrows)
        {
            scratch._Deal = MCDeal{.Type = static_cast<int32_t>(type), .Most = Spun, .Held = held};
            scratch.PaintDialog(painter);
        }
    }
}

void MCPurchaseClassic::PaintIcon(MCPainter& painter)
{
    if (!_Carry.has_value())
    {
        return;
    }

    constexpr int size = MCClassicParts::IconSize;
    MCPainter icon = painter.Clipped(_Carry->IconX, _Carry->IconY, size, size).At(_Carry->IconX, _Carry->IconY);

    if (_Carry->Inventory.has_value())
    {
        _Inventory.PaintIcon(icon, *_Carry->Inventory);
    }
    else
    {
        // The row drawn so its square's corner is the icon's, over the store's black (the pilots' over none).
        const MCStoreRow& row = *_Carry->Store;
        icon.Fill(0, 0, size, size, row.Pilot != nullptr ? uint8_t{0} : Black);
        MCPainter drawn = icon.At(-StoreIconFromRowX, -(row.Pilot != nullptr ? PilotIconFromRowY : StoreIconFromRowY));
        PaintStoreRow(drawn, row);
    }

    MCClassicParts::PaintIconEdge(icon, size, size);
}

void MCPurchaseClassic::PaintDialog(MCPainter& painter) const
{
    if (!_Deal.has_value())
    {
        return;
    }

    const MCDeal& deal = *_Deal;
    MCPainter box = painter.At(DialogLeft + _Host.Extra() / 2, DialogTop);
    box.Fill(0, 0, DialogFrameWidth, DialogFrameHeight, Black);
    box.Picture(0, 0, DialogFrameWidth, DialogFrameHeight, DialogFrame);
    const bool spinner = deal.Most != 1;

    if (spinner)
    {
        box.Picture(SpinLeft, SpinUpTop, SpinWidth, SpinHeight, SpinUpArt);
        box.Picture(SpinLeft, SpinDownTop, SpinWidth, SpinHeight, SpinDownArt);
    }

    box.Picture(AcceptLeft, ButtonsTop, ButtonWidth, ButtonHeight, AcceptArt);
    box.Picture(CancelLeft, ButtonsTop, ButtonWidth, ButtonHeight, CancelArt);

    if (deal.Picture)
    {
        MCPainter picture = box.Clipped(DialogPictureLeft, DialogPictureTop, DialogPictureSize, DialogPictureSize)
                                .At(DialogPictureLeft, DialogPictureTop);
        deal.Picture(picture);
    }

    box.Text(LabelLeft, CostTop, *MedWhiteFont, GameString(CostString));
    box.Text(UnitsLeft, CostTop, *MedWhiteFont, GameString(PointsString));
    box.Text(LabelLeft, QuantityLabelTop, *MedWhiteFont, GameString(QuantityString));
    box.Text(RemainingLeft, RemainingTop, *MedWhiteFont, GameString(RemainingString));
    box.Text(UnitsLeft, RemainingTop, *MedWhiteFont, GameString(PointsString));
    box.Text(TitleLeft, TitleTop, *MedWhiteFont, deal.Title);
    box.Text(TitleLeft, SubtitleTop, deal.Type == FireType ? *MedRedFont : *MedWhiteFont, deal.Subtitle);

    // The figures, right at 0x8e as the black font measures them.
    const std::string cost = std::to_string(std::abs(deal.UnitCost));
    box.Text(FiguresRight - MedBlackFont->Width(cost), CostTop, *MedWhiteFont, cost);
    const std::string left = std::to_string(ResourcePoints - deal.Quantity * deal.UnitCost);
    box.Text(FiguresRight - MedBlackFont->Width(left), RemainingTop, *MedWhiteFont, left);
    const std::string quantity = std::to_string(deal.Quantity);
    box.Text((QuantityWidth - MedBlackFont->Width(quantity)) / 2 + QuantityLeft, QuantityTop, *MedWhiteFont, quantity);

    if (deal.Type >= 0 && static_cast<size_t>(deal.Type) < KindTitles.size())
    {
        box.Picture(KindTitleLeft, KindTitleTop, KindTitleWidth, KindTitleHeight,
                    KindTitles[static_cast<size_t>(deal.Type)]);
    }

    if (deal.Held > 0)
    {
        box.Picture(SpinLeft, SpinUpTop, SpinWidth, SpinHeight, SpinUpHeldArt);
    }
    else if (deal.Held < 0)
    {
        box.Picture(SpinLeft, SpinDownTop, SpinWidth, SpinHeight, SpinDownHeldArt);
    }
}
