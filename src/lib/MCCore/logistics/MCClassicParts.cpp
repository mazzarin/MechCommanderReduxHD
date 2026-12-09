#include "stdafx.h"
#include "logistics/MCClassicParts.h"
#include "MCPort.h"
#include "gui/MCGuiFont.h"
#include "gui/MCGuiGlobals.h"
#include "logistics/MCCampaignMenu.h"
#include "gui/MCGuiSystem.h"
#include "logistics/MCMechBay.h"
#include "logistics/MCSmuti.h"
#include "main/MCGamePaths.h"
#include "main/MCGameStrings.h"
#include "main/MCInventoryList.h"
#include "main/MCLogMech.h"
#include "main/MCLogVehicle.h"
#include "main/MCLogWarrior.h"
#include "main/MCLogWarriorList.h"
#include "main/MCLogistics.h"
#include "main/MCLogisticsShared.h"
#include "mission/MCMission.h"
#include "object/MCMasterComponent.h"
#include "sound/MCSoundSystem.h"
#include "ui/MCRmlArt.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>

namespace
{
    /// <summary>Release 12's palette entries (the logistics palette, lsrupm05) its parts were painted in.</summary>
    constexpr uint8_t Black = 0x10;
    constexpr uint8_t Wiped = 0x00;
    constexpr uint8_t TileTrack = 0x12;
    constexpr uint8_t BoxTrack = 0x13;
    constexpr uint8_t Good = 0x0b;
    constexpr uint8_t Fair = 0xf2;
    constexpr uint8_t Poor = 0xef;
    constexpr uint8_t FrameDark = 0x32;
    constexpr uint8_t FrameLight = 0x15;
    constexpr uint8_t SkillWell = 0x32;
    constexpr uint8_t SkillWellLow = 0x14;
    constexpr uint8_t SkillWellMid = 0x33;
    constexpr uint8_t BarLight = 0xe3;
    constexpr uint8_t BarMid = 0xe4;
    constexpr uint8_t BarDark = 0xe5;
    constexpr uint8_t TonsTop = 0xed;
    constexpr uint8_t TonsMid = 0xce;
    constexpr uint8_t TonsLow = 0xae;
    constexpr uint8_t PipLight = 0xcf;
    constexpr uint8_t PipDark = 0xee;
    constexpr uint8_t ExtensionEdge = 0xec;
    constexpr uint8_t ExtensionMid = 0x0c;
    constexpr uint8_t ExtensionDark = 0x54;
    constexpr uint8_t DragDark = 0x87;
    constexpr uint8_t SliderEdge = 0x35;
    constexpr uint8_t SliderLight = 0x1c;
    constexpr uint8_t SliderFill = 0x1a;
    constexpr uint8_t SliderShadow = 0x17;
    constexpr uint8_t IconEdge = 0xea;

    /// <summary>A status at or over this is good (green), over the next fair (yellow), else poor (red).</summary>
    constexpr float GoodStatus = 0.5f;
    constexpr double FairStatus = 0.2;

    constexpr std::string_view ArtScheme = "art:logart/";
    constexpr std::string_view MechTileArt = "art:logart/lscupm00";
    constexpr std::string_view VehicleTileArt = "art:logart/lscupv00";
    constexpr std::string_view NoPilotPicture = "art:pilot{:02}";
    constexpr std::string_view NoPilotPortrait = "art:logart/pilot{:02}";

    /// <summary>The tile's places (release 12's PaintBlock).</summary>
    constexpr int NameTop = 3;
    constexpr int BodyLeft = 2;
    constexpr int BodyTop = 0xe;
    constexpr int BodyWidth = 0x19;
    constexpr int BodyHeight = 0x1e;
    constexpr int VehicleLeft = 0xd;
    constexpr int PilotLeft = 0x1c;
    constexpr int PilotWidth = 22;
    constexpr int PilotHeight = 30;
    constexpr int StatusLeft = 3;
    constexpr int StatusRight = 0x19;
    constexpr int StatusRows = 0xb;
    constexpr float StatusSpan = 23.0f;
    constexpr int HealthRight = 0x2f;
    constexpr float HealthPixels = 3.0f;
    constexpr float HealthLeft = 31.0f;

    /// <summary>The scroll column's art and its arrows' heights (release 12's MCScrollPane).</summary>
    constexpr std::string_view TrackArt = "art:logart/scroll";
    constexpr std::string_view UpArt = "art:logart/supbup";
    constexpr std::string_view DownArt = "art:logart/sdnbup";
    constexpr std::string_view UpHeldArt = "art:logart/lscsb03";
    constexpr std::string_view DownHeldArt = "art:logart/lscsb04";
    constexpr int TrackHeight = 5;
    constexpr int UpHeight = 16;
    constexpr int DownHeight = 15;
    constexpr int UpHeldHeight = 13;
    constexpr int DownHeldHeight = 12;
    /// <summary>Release 12's percents: a hundredth as a double and as the float it multiplied the slider by.</summary>
    constexpr double Hundredth = 0.01;
    constexpr double SliderScale = 0.01f;
    constexpr double Percent = 100.0;

    /// <summary>The weapon list's ranges (by long range) and its headings' strings.</summary>
    constexpr float ShortRange = 76.0f;
    constexpr float MediumRange = 151.0f;
    constexpr int ListCount = 4;
    constexpr uint32_t ShortTitle = 0x55;
    constexpr uint32_t MediumTitle = 0x50;
    constexpr uint32_t LongTitle = 0x6d;
    constexpr uint32_t SensorTitle = 0x6f;
    constexpr uint8_t ShortStripe = 0x0e;
    constexpr uint8_t MediumStripe = 0xe5;
    constexpr uint8_t LongStripe = 0xee;
    constexpr uint8_t SensorStripe = 0x14;
    constexpr char ShortGlyph = 0x1d;
    constexpr char MediumGlyph = 0x1e;
    constexpr char LongGlyph = 0x1f;
    constexpr char InnerSphereGlyphs = 0x5e;
    constexpr int ClanTech = 1;
    constexpr int StringBuffer = 0xfe;

    /// <summary>The briefing box's block (release 12's MCMechRepairBlock in its briefing layout).</summary>
    constexpr std::string_view BriefingBase = "art:logart/lsbbkm00";
    constexpr int BaseWidth = 427;
    constexpr int BaseHeight = 111;
    constexpr std::array<std::string_view, 3> ChassisNames = {"lscflma", "lscflmw", "lscflmj"};
    constexpr int ChassisLeft = 5;
    constexpr int ChassisTop = 4;
    constexpr int ChassisWidth = 100;
    constexpr int ChassisHeight = 12;
    constexpr int SideLeft = 0xdc;
    constexpr int SideTop = 8;
    constexpr int SideWidth = 14;
    constexpr int SideHeight = 100;
    constexpr int TonnageLeft = 6;
    constexpr int TonnageTop = 0x12;
    constexpr uint32_t TonnageString = 0x4e;
    constexpr int ButtonsLeft = 0xf8;
    constexpr int ItemsTop = 3;
    constexpr int StructureTop = 0x17;
    constexpr int ButtonWidth = 66;
    constexpr int ButtonHeight = 16;
    constexpr std::string_view ItemsOff = "art:logart/lsrupm06";
    constexpr std::string_view StructureOff = "art:logart/lsrupm07";
    constexpr int DiagramLeft = 0x8e;
    constexpr int DiagramTop = 8;
    constexpr int DiagramWidth = 0x4b;
    constexpr int DiagramHeight = 100;

    /// <summary>The 'MECH BAY's 'Mech row (release 12's MCMechRepairBlock::DrawRow): what moves from the briefing layout.</summary>
    constexpr std::string_view RepairBase = "art:logart/lsrupm00";
    constexpr int RepairSideLeft = 0xd6;
    constexpr int RepairDiagramLeft = 0x88;
    constexpr int RepairButtonsLeft = MCMechBay::KnobLeft;
    constexpr std::string_view ItemsOn = "art:logart/lsrupm01";
    constexpr std::string_view StructureOn = "art:logart/lsrupm02";
    constexpr std::string_view ItemsPressed = "art:logart/lsrupm03";
    constexpr std::string_view StructurePressed = "art:logart/lsrupm04";
    constexpr std::string_view LiftedPilotArt = "art:logart/lsrupm10";
    constexpr int LiftedPilotLeft = 6;
    constexpr int LiftedPilotTop = 0x21;
    constexpr int LiftedPilotWidth = 96;
    constexpr int LiftedPilotHeight = 73;
    /// <summary>The picked row's frame (its right and bottom lines at the block's width + 1 and height - 2).</summary>
    constexpr int FrameRight = 0x19b;
    constexpr int FrameBottom = 0x6e;
    constexpr int RowTonsLeft = 0x15e;
    constexpr double RowTonsPixels = 53.0;

    /// <summary>A vehicle's row (release 12's MCVehicleRepairBlock::PaintRow) in the 'MECH BAY and the briefing box.</summary>
    constexpr std::string_view VehicleRepairBase = "art:logart/lsrupv00";
    constexpr std::string_view VehicleBriefingBase = "art:logart/lsbbkv00";
    constexpr int VehicleBriefingWidth = 427;
    constexpr int VehicleBriefingHeight = 111;
    constexpr std::string_view VehicleNameArt = "art:logart/lscflv{:02}";
    constexpr int VehicleNameWidth = 120;
    constexpr std::string_view VehicleMaskArt = "art:logart/vmask{:02}";
    constexpr int VehicleRepairDiagramLeft = 0x11d;
    constexpr int VehicleBriefingDiagramLeft = 0x124;
    constexpr int VehicleItemsLeft = 0x8e;
    constexpr int VehicleItemsTop = 0x16;
    constexpr int VehicleTextLeft = 6;
    constexpr int VehicleTonnageTop = 0x11;
    constexpr int VehicleSpeedTop = 0x29;
    constexpr int VehicleClassTop = 0x3b;
    constexpr uint32_t VehicleTonnageString = 0x53;
    /// <summary>The picked vehicle's frame (1 pixel inside the 'Mech row's on the right and the bottom).</summary>
    constexpr int VehicleFrameRight = 0x19a;
    constexpr int VehicleFrameBottom = 0x6d;
    constexpr int VehicleLocations = 5;
    /// <summary>A vehicle's status (release 12's SetBar): each location's armour counts 60%, at least 40% each.</summary>
    constexpr double ArmourShare = 0.6;
    constexpr double ArmourFloor = 0.4;
    constexpr size_t RearLocation = 4;

    /// <summary>Release 12's RepairShade of the share left: 0 none, 1 from 76%, 2 from 51%, 3 from 26%, 4 under.</summary>
    int RepairShade(uint32_t current, uint32_t maximum)
    {
        const uint32_t percent = maximum == 0 ? 0 : current * 100 / maximum;
        return percent >= 0x33 ? (percent < 0x4c ? 2 : 1) : (percent >= 0x1a ? 3 : (percent != 0 ? 4 : 0));
    }

    /// <summary>Release 12's SetBar's status of <paramref name="vehicle"/>: its firepower left times its armour.</summary>
    double VehicleStatus(const MCLogVehicle& vehicle)
    {
        double working = 0.0;
        double total = 0.0;

        for (const std::shared_ptr<MCLogInventoryItem>& item : vehicle.Inventory->Items)
        {
            const MCMasterComponent& component = MasterComponentList[item->MasterID];

            if (!IsWeapon(component.Form) || item->Stats.empty())
            {
                continue;
            }

            const int16_t value = WeaponWorth(component);

            for (const std::shared_ptr<MCLogInventoryStat>& stat : item->Stats)
            {
                working += stat->Hits == 0 ? value : 0;
                total += value;
            }
        }

        const double firepower = total != 0.0 ? working / total : 1.0;
        const auto armour = [&vehicle](size_t location)
        {
            return static_cast<double>(vehicle.CurArmorPoints[location]) / vehicle.MaxArmorPoints[location] *
                       ArmourShare +
                   ArmourFloor;
        };

        // A vehicle without a rear location (its maximum none) counts it whole.
        const double rear =
            static_cast<float>(vehicle.MaxArmorPoints[RearLocation]) != 0.0f ? armour(RearLocation) : 1.0;
        return rear * armour(3) * armour(2) * armour(1) * armour(0) * firepower;
    }

    /// <summary>
    /// <paramref name="vehicle"/>'s damage diagram as release 12's DrawDamageDiagram drew it: each location's armour
    /// frame in its shade's colour, in passes by shade (a later shade over an earlier).
    /// </summary>
    std::string VehicleDiagramSource(const MCLogVehicle& vehicle)
    {
        std::string frames;

        for (int pass = 0; pass < static_cast<int>(MCRmlArt::ClassicArmourShades.size()); ++pass)
        {
            for (int location = 0; location < VehicleLocations; ++location)
            {
                const auto at = static_cast<size_t>(location);

                if (RepairShade(vehicle.CurArmorPoints[at], vehicle.MaxArmorPoints[at]) != pass)
                {
                    continue;
                }

                frames += std::format("{}{}:{:02x}", frames.empty() ? "" : ",", location,
                                      MCRmlArt::ClassicArmourShades[static_cast<size_t>(pass)]);
            }
        }

        return std::format("{}vr1{:02}/{}/{:02x}", MCRmlArt::ClassicShapesScheme, vehicle.NameIndex, frames,
                           MCRmlArt::ClassicArmourDrawn);
    }

    /// <summary>The pilot's places in the block (release 12's PaintPilot), and the status bar's.</summary>
    constexpr int PortraitLeft = 6;
    constexpr int PortraitTop = 0x26;
    constexpr int PortraitSize = 30;
    constexpr int CallsignLeft = 0x2d;
    constexpr int CallsignTop = 0x2a;
    constexpr int RankTop = 0x3c;
    constexpr uint32_t FirstRank = 0x70;
    constexpr int Ranks = 4;
    constexpr int SkillLeft = 0x2e;
    constexpr int SkillWidth = 0x36;
    constexpr std::array<std::pair<size_t, int>, 4> SkillBars = {{{3, 0x4a}, {0, 0x53}, {1, 0x5c}, {2, 0x65}}};
    constexpr int PipLeft = 0xc;
    constexpr int PipTop = 0x22;
    constexpr int PipStep = 3;
    /// <summary>A description's first font, %fc4, made %fc9 (the blue drop font: release 12's PrepareInfoDescription).</summary>
    constexpr size_t DescriptionFontAt = 3;
    constexpr char DescriptionFont = '9';
    constexpr int StatusBarTop = 2;
    constexpr int StatusBarBottom = 5;
    constexpr int BriefingStatusLeft = 0x8e;
    constexpr int BriefingStatusRight = 0xd8;
    constexpr int RepairStatusLeft = 0x88;
    constexpr int RepairStatusRight = 0xd2;
    constexpr double StatusBarSpan = 74.0;
    constexpr double BriefingStatusFrom = 142.0;
    constexpr double RepairStatusFrom = 136.0;

    /// <summary>The battle rating's gauge (release 12's PaintBR).</summary>
    constexpr std::string_view RatingArt = "art:logart/lsrupm09";
    constexpr int RatingLeft = 0x72;
    constexpr int RatingTop = 5;
    constexpr int RatingWidth = 9;
    constexpr int RatingHeight = 85;
    constexpr double MostRating = 18010.0;
    constexpr double RatingPixels = 80.0;

    /// <summary>The three sliders' tracks and knob (release 12's PaintSlider).</summary>
    constexpr std::array<int, 3> SliderTops = {0x37, 0x4c, 0x61};
    constexpr std::string_view SliderTrackFormat = "art:logart/lsrupm{}";
    constexpr int FirstSliderArt = 0xb;
    constexpr int SliderTrackWidth = 66;
    constexpr int SliderTrackHeight = 9;
    constexpr std::string_view KnobArt = "art:logart/lsrupm05";
    constexpr int KnobWidth = 5;
    constexpr int KnobHeight = 8;
    constexpr int BriefingShift = 0xe;

    std::string Without(std::string_view picture, std::string_view ending)
    {
        std::string name(picture);

        if (name.size() > ending.size() && std::equal(ending.rbegin(), ending.rend(), name.rbegin(),
                                                      [](char a, char b) { return a == std::tolower(b); }))
        {
            name.resize(name.size() - ending.size());
        }

        std::ranges::replace(name, '\\', '/');
        return name;
    }

    uint8_t StatusColour(float status)
    {
        return !(status < GoodStatus) ? Good : (status > FairStatus ? Fair : Poor);
    }

    /// <summary>Release 12's PaintStatusBar: the 'Mech's status along the block's top.</summary>
    void PaintStatusBar(MCPainter& painter, float status, bool repairLayout)
    {
        const int left = repairLayout ? RepairStatusLeft : BriefingStatusLeft;
        const int right = repairLayout ? RepairStatusRight : BriefingStatusRight;

        for (int y = StatusBarTop; y <= StatusBarBottom; ++y)
        {
            painter.Line(left, y, right, y, BoxTrack);
        }

        if (status == 0.0f)
        {
            return;
        }

        const auto end = static_cast<int32_t>(static_cast<double>(status) * StatusBarSpan +
                                              (repairLayout ? RepairStatusFrom : BriefingStatusFrom));

        for (int y = StatusBarTop; y <= StatusBarBottom; ++y)
        {
            painter.Line(left, y, end, y, StatusColour(status));
        }
    }

    /// <summary>Release 12's PaintPilot: the status bar, the portrait, the callsign, rank, skills and health.</summary>
    void PaintPilot(MCPainter& painter, const MCLogMech& mech, float status, bool repairLayout)
    {
        const std::shared_ptr<MCLogWarrior> warrior = MCClassicParts::PilotOf(mech);
        PaintStatusBar(painter, status, repairLayout);
        const std::string portrait = warrior == nullptr ? std::format(NoPilotPortrait, mech.PilotIndex)
                                                        : MCClassicParts::PortraitSource(warrior->Picture);
        painter.Picture(PortraitLeft, PortraitTop, PortraitSize, PortraitSize, portrait);

        if (warrior == nullptr)
        {
            return;
        }

        painter.Text(CallsignLeft, CallsignTop, *YellowDropFont, warrior->Callsign);
        // An out-of-range rank shows the portrait's file name, which the text buffer last held.
        const std::string rank = warrior->Rank >= 0 && warrior->Rank < Ranks
                                     ? LoadGameString(FirstRank + static_cast<uint32_t>(warrior->Rank), StringBuffer)
                                     : std::format("{}logart\\{}", ArtPath, warrior->Picture);
        painter.Text(CallsignLeft, RankTop, *YellowDropFont, rank);

        for (const auto& [skill, top] : SkillBars)
        {
            MCClassicParts::PaintSkillBar(painter, warrior->Skills[skill], SkillLeft, top, SkillWidth);
        }

        MCClassicParts::PaintPips(painter, PipLeft, PipTop, static_cast<int32_t>(warrior->Health));
    }

    /// <summary>Release 12's PaintBR: the battle rating's gauge, the pilot's modifier on it.</summary>
    void PaintRating(MCPainter& painter, const MCLogMech& mech)
    {
        const int32_t rating = mech.BattleRating;
        const auto clamped = static_cast<int32_t>(rating > MostRating ? MostRating : static_cast<double>(rating));
        const auto bar = static_cast<int32_t>(static_cast<double>(clamped) * (1.0 / MostRating) * RatingPixels);
        painter.Picture(RatingLeft, RatingTop, RatingWidth, RatingHeight, RatingArt);
        const int barTop = 0x57 - bar;
        painter.Line(0x74, 0x58, 0x78, 0x58, BarDark);
        painter.Line(0x74, barTop, 0x78, barTop, BarLight);
        const int top0 = 0x58 - bar;
        painter.Line(0x73, 0x57, 0x73, top0, BarLight);
        painter.Line(0x79, 0x57, 0x79, top0, BarDark);

        for (int x = 0x74; x <= 0x78; ++x)
        {
            painter.Line(x, 0x57, x, top0, BarMid);
        }

        painter.Line(0x74, 0x56 - bar, 0x78, 0x56 - bar, Black);
        painter.Pixel(0x73, barTop, Black);
        painter.Pixel(0x79, barTop, Black);
        const int32_t modifier = mech.PilotModifier;

        if (modifier > 0)
        {
            // A good pilot: a red extension on top (up to the 18010 mark, and at least 7 pixels down from the top).
            const double extra =
                clamped + modifier <= MostRating ? static_cast<double>(modifier) : MostRating - clamped;
            const auto added = static_cast<int32_t>(static_cast<double>(static_cast<int32_t>(extra)) *
                                                    (1.0 / MostRating) * RatingPixels);
            int extensionTop = 0x58 - added - bar;

            if (extensionTop < 7)
            {
                extensionTop = 0x52 - bar;
            }

            if (extensionTop != 0)
            {
                painter.Line(0x73, barTop, 0x73, extensionTop, ExtensionEdge);

                for (int x = 0x74; x <= 0x78; ++x)
                {
                    painter.Line(x, barTop, x, extensionTop, ExtensionMid);
                }

                painter.Line(0x79, barTop, 0x79, extensionTop, ExtensionDark);
                painter.Line(0x74, extensionTop - 1, 0x78, extensionTop - 1, ExtensionEdge);
            }
        }
        else if (modifier < 0)
        {
            // A poor pilot: the top of the bar turns dark.
            int taken = ~static_cast<int32_t>(static_cast<double>(modifier) * (1.0 / MostRating) * RatingPixels);
            taken = std::min(taken, bar);

            if (taken != 0)
            {
                painter.Line(0x74, barTop, 0x78, barTop, TonsLow);
                const int bottom = taken - bar + 0x58;
                painter.Line(0x73, top0, 0x73, bottom, TonsLow);

                for (int x = 0x74; x <= 0x78; ++x)
                {
                    painter.Line(x, top0, x, bottom, TonsMid);
                }

                painter.Line(0x79, top0, 0x79, bottom, TonsTop);
            }
        }
    }

    /// <summary>Release 12's PaintSlider: a repair slider's track, the parts repaired, the knob.</summary>
    void PaintSlider(MCPainter& painter, const MCLogMech& mech, int slider, bool briefing)
    {
        const MCMechBay::MCKnobs knobs = MCMechBay::KnobsOf(mech);
        const std::array<int, 3> starts = {knobs.ArmorStart, knobs.InternalStart, knobs.EngineStart};
        const std::array<int, 3> positions = {mech.RepairSliders.Armor, mech.RepairSliders.Internal,
                                              mech.RepairSliders.Engine};
        const int start = starts[static_cast<size_t>(slider)];
        const int position = positions[static_cast<size_t>(slider)];
        const int y = SliderTops[static_cast<size_t>(slider)];
        painter.Picture(briefing ? ButtonsLeft : MCMechBay::KnobLeft, y, SliderTrackWidth, SliderTrackHeight,
                        std::format(SliderTrackFormat, slider + FirstSliderArt));
        // The track left of the knob: the part repaired before (grey), then the part repaired by this drag (red).
        const int shift = briefing ? BriefingShift : 0;

        if (0xec < position)
        {
            const int left = shift + 0xec;
            const int startX = start + shift;

            if (left < startX - 1)
            {
                painter.Line(left, y + 1, startX - 1, y + 1, BarLight);

                for (int row = y + 2; row <= y + 6; ++row)
                {
                    painter.Line(left, row, startX - 1, row, BarMid);
                }

                painter.Line(left, y + 7, startX - 1, y + 7, BarDark);
                painter.Line(shift + 0xeb, y + 2, shift + 0xeb, y + 6, BarLight);
            }

            if (start < position)
            {
                const int right = shift - 1 + position;
                const int from = startX < 0xec ? 0xec : startX;
                painter.Line(from, y + 1, right, y + 1, ExtensionEdge);

                for (int row = y + 2; row <= y + 6; ++row)
                {
                    painter.Line(from, row, right, row, ExtensionMid);
                }

                painter.Line(from, y + 7, right, y + 7, DragDark);
                painter.Line(from - 1, y + 2, from - 1, y + 6, ExtensionEdge);
            }
        }

        painter.Picture(shift + position, y, KnobWidth, KnobHeight, KnobArt);
    }
}

std::shared_ptr<MCLogWarrior> MCClassicParts::PilotOf(const MCLogMech& mech)
{
    std::shared_ptr<MCLogWarrior> warrior;

    if (!mech.LocalPart)
    {
        warrior = mech.NetworkPilot.lock();
    }
    else if (GlobalLog() != nullptr && GlobalLog()->AssignedWarriorList != nullptr)
    {
        GlobalLog()->AssignedWarriorList->GetWarriorInfo(mech.PilotIndex, warrior);
    }

    return warrior;
}

std::string MCClassicParts::PortraitSource(std::string_view picture)
{
    return std::string(ArtScheme) + Without(picture, ".tga");
}

void MCClassicParts::PaintSkillBar(MCPainter& painter, int32_t value, int x, int y, int width)
{
    const int right = x + width;
    painter.Line(x, y, right - 1, y, SkillWell);
    painter.Line(x, y + 1, x, y + 2, SkillWell);
    painter.Line(x + 1, y + 3, right - 1, y + 3, SkillWellLow);
    painter.Line(right, y + 1, right, y + 2, SkillWellLow);
    painter.Line(x + 1, y + 1, right - 1, y + 1, SkillWellMid);
    painter.Line(x + 1, y + 2, right - 1, y + 2, SkillWellMid);

    if (value == 0)
    {
        return;
    }

    const double scale =
        static_cast<double>(width) / (static_cast<double>(MaxPilotSkill) - static_cast<double>(MinPilotSkill));
    const int end = static_cast<int32_t>((static_cast<double>(value) - static_cast<double>(MinPilotSkill)) * scale) + x;
    painter.Line(x + 1, y, end - 1, y, BarLight);
    painter.Line(x, y + 1, x, y + 2, BarLight);
    painter.Line(x + 1, y + 3, end - 1, y + 3, BarDark);
    painter.Line(end, y + 1, end, y + 2, BarDark);
    painter.Line(x + 1, y + 1, end - 1, y + 1, BarMid);
    painter.Line(x + 1, y + 2, end - 1, y + 2, BarMid);
    painter.Line(end + 1, y + 1, end + 1, y + 2, Black);
    painter.Pixel(end, y, Black);
    painter.Pixel(end, y + 3, Black);
}

uint64_t MCClassicParts::NowMs()
{
    return SDL_GetTicks();
}

void MCClassicParts::PlayPilotSpeech(const std::string& audio, int32_t speech)
{
    if (const std::shared_ptr<MCSoundSystem> sound = SoundSystem(); sound != nullptr)
    {
        sound->PlayPilotSpeech(audio, speech);
    }
}

void MCClassicParts::PaintIconEdge(MCPainter& painter, int width, int height)
{
    painter.Line(0, 0, width - 1, 0, IconEdge);
    painter.Line(0, 1, 0, height - 2, IconEdge);
    painter.Line(width - 1, 1, width - 1, height - 2, IconEdge);
    painter.Line(0, height - 1, width - 1, height - 1, IconEdge);
}

void MCClassicParts::PaintPips(MCPainter& painter, int x, int y, int pips)
{
    for (; pips > 0; --pips)
    {
        painter.Pixel(x, y, PipLight);
        painter.Pixel(x + 1, y, PipLight);
        painter.Pixel(x + 1, y + 1, PipDark);
        painter.Pixel(x, y + 1, PipLight);
        x += PipStep;
    }
}

void MCClassicParts::PaintDescription(MCPainter& painter, std::string_view description, int x, int y, int width,
                                      int height)
{
    if (description.empty())
    {
        return;
    }

    std::string text(description);

    if (text.size() > DescriptionFontAt)
    {
        text[DescriptionFontAt] = DescriptionFont;
    }

    std::vector<MCSmuti::MCRun> runs;
    MCSmuti& formatter = GuiSystem().TextFormatter;
    formatter.Runs = runs;
    formatter.Process(text, std::nullopt, width, 0);
    formatter.Runs.reset();
    MCPainter view = painter.Clipped(x, y, width, height).At(x, y);

    for (const MCSmuti::MCRun& run : runs)
    {
        if (run.Font != nullptr)
        {
            view.Text(run.X, run.Y, *run.Font, run.Text);
        }
    }
}

void MCClassicParts::PaintTile(MCPainter& painter, const MCLogPart& part, bool framed)
{
    const bool isMech = part.PartType == MCClassicParts::MechPartType;
    painter.Picture(0, 0, TileWidth, TileHeight, isMech ? MechTileArt : VehicleTileArt);
    const auto writeName = [&painter](std::string_view name)
    {
        const std::string text(name);
        painter.Text((TileWidth - GreenFont->Width(text)) / 2, NameTop, *GreenFont, text);
    };

    if (!isMech)
    {
        writeName(part.FileName);
        painter.Picture(VehicleLeft, BodyTop, BodyWidth, BodyHeight,
                        MCRmlArt::UnitSource(part) + std::string(MCRmlArt::AsReleased));
    }
    else
    {
        const auto& mech = static_cast<const MCLogMech&>(part);
        const std::shared_ptr<MCLogWarrior> warrior = PilotOf(mech);
        // Port fix: a mech without a pilot shows no callsign (the original read through null).
        writeName(warrior != nullptr ? warrior->Callsign : "");
        painter.Fill(BodyLeft, BodyTop, BodyWidth, BodyHeight, Black);
        painter.Picture(BodyLeft, BodyTop, BodyWidth, BodyHeight,
                        MCRmlArt::UnitSource(part) + std::string(MCRmlArt::AsReleased));
        const std::string picture = warrior == nullptr ? std::format(NoPilotPicture, mech.PilotIndex)
                                                       : MCCampaignMenu::PilotSource(warrior->Picture);
        painter.Picture(PilotLeft, BodyTop, PilotWidth, PilotHeight, picture);

        // The mech's status bar (green, yellow, red) and the pilot's health bar.
        painter.Line(StatusLeft, StatusRows, StatusRight, StatusRows, TileTrack);
        painter.Line(StatusLeft, StatusRows + 1, StatusRight, StatusRows + 1, TileTrack);
        const float status = mech.CalcStatus();

        if (status != 0.0f)
        {
            const int barEnd = static_cast<int32_t>(status * StatusSpan) + StatusLeft;
            painter.Line(StatusLeft, StatusRows, barEnd, StatusRows, StatusColour(status));
            painter.Line(StatusLeft, StatusRows + 1, barEnd, StatusRows + 1, StatusColour(status));
        }

        if (warrior != nullptr && warrior->Health < MCLogWarrior::FullHealth)
        {
            const auto healthEnd = static_cast<int32_t>(warrior->Health * HealthPixels + HealthLeft);
            painter.Line(healthEnd, StatusRows, HealthRight, StatusRows, Black);
            painter.Line(healthEnd, StatusRows + 1, HealthRight, StatusRows + 1, Black);
        }
    }

    if (framed)
    {
        // In a slot: a bevelled frame.
        painter.Line(0, 0, TileWidth - 1, 0, FrameDark);
        painter.Line(0, 1, 0, TileHeight - 2, FrameDark);
        painter.Line(0, TileHeight - 1, TileWidth - 1, TileHeight - 1, FrameLight);
        painter.Line(TileWidth - 1, 0, TileWidth - 1, TileHeight - 2, FrameLight);
    }
}

void MCClassicParts::MCScroll::Show(int height, bool keep)
{
    _ContentHeight = height;
    _ScrollUnit = static_cast<float>(height * Hundredth);
    _MaxScroll = static_cast<float>(height - _PaneHeight) / _ScrollUnit;
    float newScrollPos = 0.0f;

    if (keep && _PaneHeight <= height)
    {
        newScrollPos = static_cast<float>(_LastOffset) / static_cast<float>(height) * static_cast<float>(Percent);
    }

    _LastOffset = 0;
    SetUpSlider();
    SetScrollPos(0.0f);
    _SliderMax = _PaneHeight - _SliderHeight - ArrowHeight;

    if (newScrollPos != 0.0f)
    {
        SetScrollPos(newScrollPos);
    }
}

void MCClassicParts::MCScroll::SetUpSlider()
{
    if (_ContentHeight <= _PaneHeight)
    {
        _SliderHeight = 0;
        return;
    }

    // The slider's share of the track (the column less its two arrows) is the pane's share of the content.
    const auto paneHeight = static_cast<float>(_PaneHeight);
    _SliderHeight = std::max(
        static_cast<int32_t>(static_cast<double>(paneHeight) / _ContentHeight * (_PaneHeight - 2 * ArrowHeight)), 3);
    _SliderPos = ArrowHeight;
}

void MCClassicParts::MCScroll::SetScrollPos(float position)
{
    _ScrollPos = std::max(std::min(position, _MaxScroll), 0.0f);

    if (_SliderHeight != 0)
    {
        const auto sliderPos = static_cast<int32_t>(
            (_PaneHeight - 2 * ArrowHeight) * SliderScale * static_cast<double>(_ScrollPos) + ArrowHeight);
        _LastOffset = Offset();
        _SliderPos = sliderPos;
    }
}

void MCClassicParts::MCScroll::SetSliderPos(int position)
{
    if (_SliderHeight == 0)
    {
        return;
    }

    _SliderPos = std::max(std::min(position, _SliderMax), ArrowHeight);
    const auto scrollPos = static_cast<float>(static_cast<double>(_SliderPos - ArrowHeight) /
                                              static_cast<double>(_PaneHeight - 2 * ArrowHeight) * Percent);
    _ScrollPos = std::min(scrollPos, _MaxScroll);
    _LastOffset = Offset();
}

int MCClassicParts::MCScroll::Offset() const
{
    return static_cast<int32_t>(static_cast<double>(_ScrollPos) * _ScrollUnit);
}

void MCClassicParts::MCScroll::Press(int y)
{
    _Grabbed = true;

    if (y < ArrowHeight)
    {
        _Arrow = -1;

        if (_RowHeight > 0)
        {
            ScrollToRow(RowAbove());
            return;
        }

        SetSliderPos(_SliderPos - BlackFont->Height());
        return;
    }

    if (y > _PaneHeight - ArrowHeight)
    {
        if (_RowHeight > 0)
        {
            ScrollToRow(NextRow());
        }
        else
        {
            SetSliderPos(BlackFont->Height() + _SliderPos);
        }

        _Arrow = 1;
        return;
    }

    // The track: grab the slider, or page toward the click.
    if (_SliderPos < y && y < _SliderHeight + _SliderPos)
    {
        _DragY = y;
        _Dragging = true;
        return;
    }

    SetSliderPos(ArrowHeight + _SliderPos <= y ? _SliderHeight + _SliderPos : _SliderPos - _SliderHeight);
}

void MCClassicParts::MCScroll::Release(bool overColumn)
{
    _Grabbed = false;
    _Dragging = false;
    _DragY = -1;
    const int released = std::exchange(_Arrow, 0);

    if (overColumn && released != 0)
    {
        SetScrollPos(_ScrollPos);
    }
}

void MCClassicParts::MCScroll::Drag(int y)
{
    if (!_Grabbed || _Arrow != 0 || !_Dragging)
    {
        return;
    }

    SetSliderPos(_SliderPos - _DragY + y);
    _DragY = y;
}

void MCClassicParts::MCScroll::Repeat(int y)
{
    if (_RowHeight <= 0)
    {
        SetSliderPos(y < ArrowHeight ? _SliderPos - BlackFont->Height() : BlackFont->Height() + _SliderPos);
        return;
    }

    // Held up, release 12's timer went a row further than a press (to the one above the one cut at the top).
    if (y < ArrowHeight)
    {
        const int offset = Offset();
        ScrollToRow(std::max(offset / _RowHeight + (offset % _RowHeight == 0 ? -1 : -2), 0));
        return;
    }

    ScrollToRow(NextRow());
}

void MCClassicParts::MCScroll::ScrollToRow(int row)
{
    const auto rowTop = static_cast<float>(_RowHeight * row);
    SetScrollPos(rowTop / static_cast<float>(_ContentHeight) * static_cast<float>(Percent));
}

int MCClassicParts::MCScroll::NextRow() const
{
    const int offset = Offset();
    return offset % _RowHeight == 0 ? offset / _RowHeight + 1 : offset / _RowHeight + 2;
}

int MCClassicParts::MCScroll::RowAbove() const
{
    const int offset = Offset();
    return offset % _RowHeight == 0 ? offset / _RowHeight - 1 : offset / _RowHeight;
}

bool MCClassicParts::MCScroll::Wheel(int steps)
{
    if (_SliderHeight == 0)
    {
        return false;
    }

    for (; steps != 0; steps += steps < 0 ? 1 : -1)
    {
        if (_RowHeight <= 0)
        {
            SetSliderPos(_SliderPos + (steps < 0 ? -BlackFont->Height() : BlackFont->Height()));
            continue;
        }

        // Down counts a pixel short of a row's top as the top (the percent can leave the offset there).
        ScrollToRow(steps < 0 ? RowAbove() : (Offset() + 1) / _RowHeight + 1);
    }

    return true;
}

std::optional<size_t> MCClassicParts::ListRowAt(const MCListPlace& list, const MCScroll& scroll, size_t rows, int x,
                                                int y, bool press, int& top)
{
    if (!press && x >= list.Left + list.ContentWidth - 1)
    {
        return std::nullopt;
    }

    // Port-only: rows in columns (release 12's one): the column under the mouse, its rows' lines down it.
    const int columns = std::max(list.Columns, 1);
    const int column = columns > 1 ? std::clamp((x - list.Left) / list.ColumnStep, 0, columns - 1) : 0;
    const int left = list.Left + column * list.ColumnStep;
    const size_t across = static_cast<size_t>(columns);
    const size_t lines = (rows + across - 1) / across;

    for (size_t line = 0; line < lines; ++line)
    {
        const size_t at = line * across + static_cast<size_t>(column);
        top = list.Top + static_cast<int>(line) * list.RowHeight - scroll.Offset();

        if (at < rows && y >= top && y <= top + list.RowHeight && (press || (x >= left && x <= left + list.RowWidth)))
        {
            return at;
        }
    }

    return std::nullopt;
}

void MCClassicParts::PaintColumn(MCPainter& painter, int x, int y, int height, const MCScroll& scroll)
{
    // The column, drawn in place: wiped, its track tiles, its arrows.
    painter.Fill(x, y, MCScroll::SliderWidth, height, Wiped);

    for (int tile = 0; tile < height / TrackHeight - 1; ++tile)
    {
        painter.Picture(x, y + TrackHeight * tile + 1, MCScroll::SliderWidth, TrackHeight, TrackArt);
    }

    painter.Picture(x, y, MCScroll::SliderWidth, UpHeight, UpArt);
    painter.Picture(x, y + height - DownHeight, MCScroll::SliderWidth, DownHeight, DownArt);

    if (scroll.HeldArrow() < 0)
    {
        painter.Picture(x, y, MCScroll::SliderWidth, UpHeldHeight, UpHeldArt);
    }
    else if (scroll.HeldArrow() > 0)
    {
        painter.Picture(x, y + height - DownHeldHeight, MCScroll::SliderWidth, DownHeldHeight, DownHeldArt);
    }

    const int rows = scroll.SliderHeight();

    if (rows <= 0)
    {
        return;
    }

    // Every row: dark edges, a light left bevel, a mid fill and a shadowed right bevel; the top row has a highlight
    // and the bottom row a shadow.
    const int top = y + scroll.SliderPos();
    constexpr std::array<std::pair<int, uint8_t>, 7> columns = {{{1, SliderEdge},
                                                                 {1, Black},
                                                                 {1, SliderLight},
                                                                 {7, SliderFill},
                                                                 {1, SliderShadow},
                                                                 {1, Black},
                                                                 {1, SliderEdge}}};
    int at = x;

    for (const auto& [width, colour] : columns)
    {
        painter.Fill(at, top, width, rows, colour);
        at += width;
    }

    painter.Fill(x + 3, top, 8, 1, SliderLight);
    painter.Fill(x + 2, top + rows - 1, 9, 1, SliderShadow);
}

MCClassicParts::MCWeaponLists MCClassicParts::WeaponLists(const MCLogMech& mech)
{
    MCWeaponLists lists;
    std::array<std::vector<int32_t>*, ListCount> entries = {&lists.Short, &lists.Medium, &lists.Long, &lists.Equipment};
    std::array<std::vector<int32_t>, ListCount> hits;
    int32_t position = 0;

    // One entry per copy, the item's position in the inventory; weapons go by long range.
    for (const std::shared_ptr<MCLogInventoryItem>& item : mech.Inventory->Items)
    {
        const int32_t at = position++;
        const MCMasterComponent& component = MasterComponentList[item->MasterID];
        size_t list = 0;

        if (IsWeapon(component.Form))
        {
            list = component.WeaponRange[3] < ShortRange ? 0 : component.WeaponRange[3] < MediumRange ? 1 : 2;
        }
        else if (IsEquipment(component.Form))
        {
            list = 3;
        }
        else
        {
            continue;
        }

        if (const MCComponentForm form = ComponentForm(item->MasterID); IsWeapon(form) || IsEquipment(form))
        {
            lists.Lines += item->Count;
        }

        // Port fix (release 12's): a count above the copies read past them; the missing copies count as undamaged.
        for (int32_t copy = 0; copy < item->Count; ++copy)
        {
            entries[list]->push_back(at);
            hits[list].push_back(
                static_cast<size_t>(copy) < item->Stats.size() ? item->Stats[static_cast<size_t>(copy)]->Hits : 0);
        }
    }

    // An exchange sort by damage, lowest first; the hits follow their entries.
    for (size_t list = 0; list + 1 < ListCount; ++list)
    {
        std::vector<int32_t>& sorted = *entries[list];
        const auto damage = [&mech](int32_t entry)
        { return MasterComponentList[static_cast<size_t>(mech.Inventory->GetMasterIDFromIndex(entry))].Damage; };

        for (size_t i = 0; i + 1 < sorted.size(); ++i)
        {
            for (size_t j = i + 1; j < sorted.size(); ++j)
            {
                if (damage(sorted[j]) < damage(sorted[i]))
                {
                    std::swap(sorted[i], sorted[j]);
                    std::swap(hits[list][i], hits[list][j]);
                }
            }
        }
    }

    for (const std::vector<int32_t>& listHits : hits)
    {
        lists.Hits.insert(lists.Hits.end(), listHits.begin(), listHits.end());
    }

    return lists;
}

std::optional<MCClassicParts::MCListedCopy> MCClassicParts::CopyAtLine(const MCLogMech& mech,
                                                                       const MCWeaponLists& lists, int line)
{
    const std::array<const std::vector<int32_t>*, ListCount> listed = {&lists.Short, &lists.Medium, &lists.Long,
                                                                       &lists.Equipment};
    // Each list's heading's line.
    int heading = 0;

    for (const std::vector<int32_t>* list : listed)
    {
        const int entry = line - heading;
        const auto size = static_cast<int>(list->size());

        if (entry <= size)
        {
            if (entry <= 0)
            {
                return std::nullopt;
            }

            // Release 12's GetInvItem: the copy is how many entries just before it are the same item.
            const auto index = static_cast<size_t>(entry - 1);
            size_t copy = 0;

            while (copy < index && (*list)[index - copy - 1] == (*list)[index])
            {
                ++copy;
            }

            std::shared_ptr<MCLogInventoryItem> item = mech.Inventory->GetItemInfo((*list)[index]);

            // Port fix (release 12's lists): a count above the copies has no copy to take.
            if (item == nullptr || copy >= item->Stats.size())
            {
                return std::nullopt;
            }

            const auto itemNum = static_cast<uint8_t>(item->Stats[copy]->ItemNum);
            return MCListedCopy{.Item = std::move(item), .ItemNum = itemNum};
        }

        heading += size + 1;
    }

    return std::nullopt;
}

int MCClassicParts::WeaponListHeight(const MCWeaponLists& lists, int paneHeight)
{
    const int lineHeight = GreenFont->Height() + 2;
    return std::max(lineHeight * (lists.Lines + 4) + 4, paneHeight);
}

void MCClassicParts::PaintWeaponList(MCPainter& painter, const MCLogMech& mech, const MCWeaponLists& lists, int width,
                                     int height)
{
    const int lineHeight = GreenFont->Height() + 2;
    painter.Fill(0, 0, width, height, Black);

    // The four headings: a coloured stripe (the first three with a black line under it) and the title.
    const auto heading = [&](int top, uint8_t colour, bool underline, uint32_t title, int titleY)
    {
        painter.Fill(0, top, width - 1, lineHeight, colour);

        if (underline)
        {
            painter.Fill(0, top + lineHeight, width - 1, 1, Black);
        }

        painter.Text(1, titleY, *WhiteFont, LoadGameString(title, StringBuffer));
    };

    const auto numShort = static_cast<int>(lists.Short.size());
    const auto numMedium = static_cast<int>(lists.Medium.size());
    const auto numLong = static_cast<int>(lists.Long.size());
    heading(0, ShortStripe, true, ShortTitle, 2);
    heading(lineHeight * (numShort + 1) + 1, MediumStripe, true, MediumTitle, lineHeight * (numShort + 1) + 3);
    const int shortAndMedium = numShort + numMedium;
    heading(lineHeight * (shortAndMedium + 2) + 2, LongStripe, true, LongTitle, lineHeight * (shortAndMedium + 2) + 4);
    const int weapons = shortAndMedium + numLong;
    heading(lineHeight * (weapons + 3) + 3, SensorStripe, false, SensorTitle, lineHeight * (weapons + 3) + 5);

    // The entries: a range glyph (clan technology has its own) and the name, grey when damaged.
    const MCInventoryList& inventory = *mech.Inventory;
    size_t hitsIndex = 0;
    const auto hitAt = [&lists](size_t index) { return index < lists.Hits.size() ? lists.Hits[index] : 0; };
    const auto weaponLine = [&](int32_t entry, char glyph, int line, int gap)
    {
        const MCMasterComponent& component =
            MasterComponentList[static_cast<size_t>(inventory.GetMasterIDFromIndex(entry))];
        const char shown = component.TechBase != ClanTech ? static_cast<char>(glyph + InnerSphereGlyphs) : glyph;
        const std::string name = std::format("{} {}", shown, component.Name);
        const MCGuiFont& font = hitAt(hitsIndex++) == 0 ? *BlueFont : *GreyFont;
        painter.Text(2, (font.Height() + 2) * line + gap, font, name);
    };

    int line = 1;

    for (const int32_t entry : lists.Short)
    {
        weaponLine(entry, ShortGlyph, line++, 2);
    }

    ++line;

    for (const int32_t entry : lists.Medium)
    {
        weaponLine(entry, MediumGlyph, line++, 3);
    }

    ++line;

    for (const int32_t entry : lists.Long)
    {
        weaponLine(entry, LongGlyph, line++, 4);
    }

    for (const int32_t entry : lists.Equipment)
    {
        ++line;
        const MCMasterComponent& component =
            MasterComponentList[static_cast<size_t>(inventory.GetMasterIDFromIndex(entry))];
        const MCGuiFont& font = hitAt(hitsIndex++) == 0 ? *BlueFont : *GreyFont;
        painter.Text(2, lineHeight * line + 5, font, component.Name);
    }
}

void MCClassicParts::PaintTonnageBar(MCPainter& painter, int x, int fill)
{
    painter.Line(x + 1, 9, x + 0x35, 9, TonsTop);
    painter.Line(x, 10, x + 0x35, 10, TonsMid);
    painter.Line(x, 11, x + 0x35, 11, TonsMid);
    painter.Line(x + 1, 12, x + 0x35, 12, TonsLow);
    painter.Line(x + 0x36, 10, x + 0x36, 11, TonsLow);

    if (fill == 0)
    {
        return;
    }

    const int end = fill + x;
    painter.Line(x + 1, 9, end, 9, BarLight);
    painter.Line(x, 10, x, 11, BarLight);
    painter.Line(x + 1, 12, end, 12, BarDark);
    painter.Line(end + 1, 10, end + 1, 11, BarDark);
    painter.Line(x + 1, 10, end, 10, BarMid);
    painter.Line(x + 1, 11, end, 11, BarMid);
    painter.Line(end + 2, 10, end + 2, 11, Black);
    painter.Pixel(end + 1, 9, Black);
    painter.Pixel(end + 1, 12, Black);
}

void MCClassicParts::PaintBriefingBlock(MCPainter& painter, const MCLogMech& mech)
{
    // The base: its art copied as it is, the chassis's name and side pictures, the tonnage line.
    painter.Picture(0, 0, BaseWidth, BaseHeight, BriefingBase);

    if (mech.NameVariant >= 0 && static_cast<size_t>(mech.NameVariant) < ChassisNames.size())
    {
        painter.Picture(
            ChassisLeft, ChassisTop, ChassisWidth, ChassisHeight,
            std::format("{}{}{:02}", ArtScheme, ChassisNames[static_cast<size_t>(mech.NameVariant)], mech.NameIndex));
    }

    painter.Picture(SideLeft, SideTop, SideWidth, SideHeight, std::format("{}lscdsm{:02}", ArtScheme, mech.NameIndex));
    painter.Text(TonnageLeft, TonnageTop, *BlueDropFont,
                 MCFormatPrintf(LoadGameString(TonnageString, StringBuffer).c_str(),
                                static_cast<double>(mech.CurTonnage), mech.WeightClassName.c_str()));

    if (mech.PilotIndex >= 0 || !mech.NetworkPilot.expired())
    {
        PaintPilot(painter, mech, mech.CalcStatus(), false);
    }

    // Painting the briefing box, release 12 found nothing to repair: its buttons are off.
    painter.Picture(ButtonsLeft, ItemsTop, ButtonWidth, ButtonHeight, ItemsOff);
    painter.Picture(ButtonsLeft, StructureTop, ButtonWidth, ButtonHeight, StructureOff);
    painter.Fill(DiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, Black);
    painter.Picture(DiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, DiagramSource(mech));
    PaintRating(painter, mech);

    for (int slider = 0; slider < static_cast<int>(SliderTops.size()); ++slider)
    {
        PaintSlider(painter, mech, slider, true);
    }
}

std::string MCClassicParts::DiagramSource(const MCLogMech& mech)
{
    // Each location's shade (release 12's RepairShade) as a digit.
    const auto shade = [](const MCLogMech::ArmorPoints& points)
    { return static_cast<char>('0' + RepairShade(points.CurArmor, points.MaxArmor)); };

    std::string shades;

    for (size_t location = 0; location < MCRmlArt::ClassicDiagramLocations; ++location)
    {
        shades += shade(mech.Internals[location]);
    }

    for (size_t location = 0; location < MCRmlArt::ClassicDiagramLocations; ++location)
    {
        shades += shade(mech.Armor[location]);
    }

    return std::format("{}{}/{}", MCRmlArt::ClassicDiagramScheme, mech.NameIndex, shades);
}

void MCClassicParts::PaintRepairRow(MCPainter& painter, const MCLogMech& mech, const MCRepairLook& look,
                                    const MCScroll& list, const MCWeaponLists& lists)
{
    // The ground: the base over black (its holes stay black where nothing covers them), the name, the side picture,
    // the tonnage line, the picked row's frame.
    painter.Fill(0, 0, RepairRowWidth, RepairRowHeight, Wiped);
    painter.Picture(0, 0, RepairRowWidth, RepairRowHeight, RepairBase);

    if (mech.NameVariant >= 0 && static_cast<size_t>(mech.NameVariant) < ChassisNames.size())
    {
        painter.Picture(
            ChassisLeft, ChassisTop, ChassisWidth, ChassisHeight,
            std::format("{}{}{:02}", ArtScheme, ChassisNames[static_cast<size_t>(mech.NameVariant)], mech.NameIndex));
    }

    painter.Picture(RepairSideLeft, SideTop, SideWidth, SideHeight,
                    std::format("{}lscdsm{:02}", ArtScheme, mech.NameIndex));
    painter.Text(TonnageLeft, TonnageTop, *BlueDropFont,
                 MCFormatPrintf(LoadGameString(TonnageString, StringBuffer).c_str(),
                                static_cast<double>(mech.CurTonnage), mech.WeightClassName.c_str()));

    if (look.Selected)
    {
        painter.Line(1, 0, FrameRight, 0, Fair);
        painter.Line(1, 0, 1, FrameBottom, Fair);
        painter.Line(1, FrameBottom, FrameRight, FrameBottom, Fair);
        painter.Line(FrameRight, 0, FrameRight, FrameBottom, Fair);
    }

    // The status bar, and the pilot with one aboard (OB-134 (fixed): none left the last pilot's picture).
    const float status = mech.CalcStatus();

    if (mech.PilotIndex >= 0 || !mech.NetworkPilot.expired())
    {
        PaintPilot(painter, mech, status, true);
    }
    else
    {
        PaintStatusBar(painter, status, true);
    }

    painter.Picture(RepairButtonsLeft, ItemsTop, ButtonWidth, ButtonHeight,
                    MCMechBay::ItemsDamaged(mech) ? ItemsOn : ItemsOff);
    painter.Picture(RepairButtonsLeft, StructureTop, ButtonWidth, ButtonHeight,
                    MCMechBay::StructureDamaged(mech) ? StructureOn : StructureOff);
    painter.Fill(RepairDiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, Black);
    painter.Picture(RepairDiagramLeft, DiagramTop, DiagramWidth, DiagramHeight, DiagramSource(mech));
    PaintRating(painter, mech);

    for (int slider = 0; slider < static_cast<int>(SliderTops.size()); ++slider)
    {
        PaintSlider(painter, mech, slider, false);
    }

    PaintTonnageBar(painter, RowTonsLeft,
                    static_cast<int32_t>(static_cast<double>(mech.WeaponTonnage) / mech.FreeTonnage * RowTonsPixels));

    // The weapon list in its pane, scrolled, its column beside it.
    if (mech.Assigned)
    {
        constexpr int listWidth = RowListWidth - MCScroll::SliderWidth;
        MCPainter view = painter.Clipped(RowListLeft, RowListTop, listWidth, RowListHeight)
                             .At(RowListLeft, RowListTop - list.Offset());
        PaintWeaponList(view, mech, lists, listWidth, WeaponListHeight(lists, RowListHeight));
        PaintColumn(painter, RowListLeft + listWidth, RowListTop, RowListHeight, list);
    }

    if (!look.Selected)
    {
        painter.Shade(0, 0, RepairRowWidth, RepairRowHeight);
    }

    if (look.PilotLifted)
    {
        painter.Picture(LiftedPilotLeft, LiftedPilotTop, LiftedPilotWidth, LiftedPilotHeight, LiftedPilotArt);
    }

    if (look.Pressed == MCRepairButton::Refit)
    {
        painter.Picture(RepairButtonsLeft, ItemsTop, ButtonWidth, ButtonHeight, ItemsPressed);
    }
    else if (look.Pressed == MCRepairButton::Repair)
    {
        painter.Picture(RepairButtonsLeft, StructureTop, ButtonWidth, ButtonHeight, StructurePressed);
    }
}

void MCClassicParts::PaintVehicleRow(MCPainter& painter, const MCLogVehicle& vehicle, bool briefing, bool selected)
{
    const int width = briefing ? VehicleBriefingWidth : RepairRowWidth;
    const int height = briefing ? VehicleBriefingHeight : RepairRowHeight;
    MCPainter back = painter.Clipped(0, 0, width, height);
    back.Picture(0, 0, width, height, briefing ? VehicleBriefingBase : VehicleRepairBase);
    back.Picture(ChassisLeft, ChassisTop, VehicleNameWidth, ChassisHeight,
                 std::format(VehicleNameArt, vehicle.NameIndex));

    // The damage diagram over the vehicle's mask, the status bar along the top.
    const int diagramLeft = briefing ? VehicleBriefingDiagramLeft : VehicleRepairDiagramLeft;
    back.Picture(diagramLeft, DiagramTop, DiagramWidth, DiagramHeight, std::format(VehicleMaskArt, vehicle.NameIndex));
    back.Picture(diagramLeft, DiagramTop, DiagramWidth, DiagramHeight, VehicleDiagramSource(vehicle));
    const double status = VehicleStatus(vehicle);
    const auto end = static_cast<int32_t>(status * StatusBarSpan + diagramLeft);

    for (int y = StatusBarTop; y <= StatusBarBottom; ++y)
    {
        back.Line(diagramLeft, y, end, y, StatusColour(static_cast<float>(status)));
    }

    // Its weapons and equipment, a "count name" line each; its tonnage, speed and class.
    int line = 0;

    for (const std::shared_ptr<MCLogInventoryItem>& item : vehicle.Inventory->Items)
    {
        const MCComponentForm form = MasterComponentList[item->MasterID].Form;

        if (IsEquipment(form) || IsWeapon(form) || form == MCComponentForm::Weapon)
        {
            back.Text(VehicleItemsLeft, (GreenFont->Height() + 1) * line + VehicleItemsTop, *GreenFont,
                      std::format("{} {}", item->Count, std::string_view(item->Name)));
            ++line;
        }
    }

    back.Text(VehicleTextLeft, VehicleTonnageTop, *BlueFont,
              MCFormatPrintf(LoadGameString(VehicleTonnageString, StringBuffer).c_str(),
                             static_cast<double>(vehicle.CurTonnage), vehicle.WeightClassName.c_str()));
    back.Text(VehicleTextLeft, VehicleSpeedTop, *YellowDropFont, std::format("{} m/s", vehicle.MaxMoveSpeed));
    back.Text(VehicleTextLeft, VehicleClassTop, *YellowDropFont, vehicle.WeightClassName);

    if (briefing)
    {
        return;
    }

    if (selected)
    {
        back.Line(1, 0, VehicleFrameRight, 0, Fair);
        back.Line(1, 0, 1, VehicleFrameBottom, Fair);
        back.Line(1, VehicleFrameBottom, VehicleFrameRight, VehicleFrameBottom, Fair);
        back.Line(VehicleFrameRight, 0, VehicleFrameRight, VehicleFrameBottom, Fair);
    }
    else
    {
        back.Shade(0, 0, width, height);
    }
}
